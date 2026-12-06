#!/usr/bin/env python3
# gbc_dev.py — play Watch 1's Game Boy Color core on the Tang Primer 25K from
# a PC, over the Dock's USB-C serial port (rtl/gbc/gbc_dev.sv has the
# protocol; docs/watch1/GBC.md, "On the devkit"). Python's standard library
# only.
#
#   gbc_dev.py play ROM [--save FILE] [--port /dev/ttyUSB1] [--baud 2000000]
#                       [--http 8770] [--no-upload]
#       loads the ROM (and its save) into the board, starts it, and shows it
#       at http://localhost:8770: arrows = D-pad, X = A, Z = B, Enter = Start,
#       Backspace or right Shift = Select; a gamepad works too. The save
#       (ROM name .sav, the watch's format: cartridge RAM, then the MBC3 clock
#       and when it was saved) is written every minute and on quit (Ctrl-C or
#       the page's button).
#   gbc_dev.py script ROM -o FILE [--save FILE]
#       what `play` sends at the start, as input for tb/gbc_dev_tb.sv
#   gbc_dev.py decode FILE [--png OUT] [--check REF.png] [--rom ROM]
#       the bench's output: the last frame (and a check against a reference
#       screenshot); --rom checks the 'D' reply of the script's read-back
#   gbc_dev.py replay FILE [--http 8770]
#       the bench's output shown in the browser page, as `play` would
import argparse, base64, http.server, json, os, queue, signal, struct, sys, threading, time, zlib

W, H = 160, 144
KEYS = ['Right', 'Left', 'Up', 'Down', 'A', 'B', 'Select', 'Start']   # buttons bits 0..7


def crc16(b, c=0xFFFF):
    for x in b:
        c ^= x << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021) & 0xFFFF if c & 0x8000 else (c << 1) & 0xFFFF
    return c


def packet(cmd, payload=b''):
    body = cmd.encode() + struct.pack('<H', len(payload)) + payload
    return b'W1' + body + struct.pack('<H', crc16(body))


# ---- the cartridge, as the watch's shell firmware reads it ----
def ram_bytes(rom):
    t, s = rom[0x147], rom[0x149]
    if t in (0x05, 0x06):
        return 512                                      # MBC2
    return [0, 2048, 8192, 32768, 131072, 65536][s] if s < 6 else 0


def header(rom):
    cgb, t = rom[0x143], rom[0x147]
    mbc1m = 1 <= t <= 3 and len(rom) == 0x100000 and rom[0x104:0x134] == rom[0x40104:0x40134]
    ctrl = (2 if cgb & 0x80 else 0) | (4 if mbc1m else 0)
    return ctrl, bytes([t, rom[0x148], rom[0x149]])


def rtc_cart(rom):
    return rom[0x147] in (0x0F, 0x10)


def title(rom):
    return rom[0x134:0x144].split(b'\0')[0].decode('ascii', 'replace').strip().title() or 'Game'


def rtc_restore(tail):
    """the MBC3 clock from a save's 14-byte tail, moved on by the time since"""
    s, m, h, dl, dh = tail[:5]
    d, flags = dl | (dh & 1) << 8, dh & 0xC0
    saved = int.from_bytes(tail[6:14], 'little')
    now = int(time.time() * 1000)
    add = (now - saved) // 1000 if not flags & 0x40 and now > saved else 0
    total = s + 60 * m + 3600 * h + add
    d += total // 86400
    total %= 86400
    if d > 511:
        d &= 511
        flags |= 0x80
    return bytes([total % 60, total // 60 % 60, total // 3600, d & 0xFF, (d >> 8 & 1) | flags, 0])


def start_packets(rom, save):
    """(packet, reply type) to load ROM and save and start the game"""
    out = [(packet('c', bytes(4)), 'A')]
    for off in range(0, len(rom), 1024):
        out.append((packet('w', struct.pack('<I', off) + rom[off:off + 1024]), 'A'))
    n = ram_bytes(rom)
    data = save[:n] if save and len(save) >= n else b'\xff' * n
    for off in range(0, n, 1024):
        out.append((packet('w', struct.pack('<I', 0x800000 + off) + data[off:off + 1024]), 'A'))
    ctrl, hdr = header(rom)
    out.append((packet('c', bytes([ctrl | 1]) + hdr), 'A'))
    if rtc_cart(rom) and save and len(save) >= n + 14:
        out.append((packet('t', rtc_restore(save[n:n + 14])), 'A'))
    out.append((packet('z'), None))
    out.append((packet('b', b'\0'), None))
    return out


# ---- what the board sends ----
class Decoder:
    def __init__(self):
        self.buf = bytearray()
        self.frame = [0] * (W * H)
        self.shown = None              # the last complete frame
        self.nframe = 0                # its number from the board
        self.frames_in = 0
        self.lines_in = 0
        self.bad = 0
        self.d_len = []                # lengths of 'D' replies still to come
        self.replies = queue.Queue()
        # lost packets: the lines between the last good line and the next good
        # line (or the frame's end) are asked for again with on_lost(y0, y1)
        self.on_lost = None
        self.lost = False
        self.last_y = -1
        self.resent = 0
        self.lock = threading.Condition()

    def feed(self, data):
        self.buf += data
        while True:
            n = self._one()
            if n == 0:
                return
            del self.buf[:n]

    def _one(self):
        b = self.buf
        i = b.find(b'W1')
        if i < 0:
            if b and b[-1:] == b'W':
                del b[:-1]
            else:
                self.lost |= bool(b)
                b.clear()
            return 0
        if i:
            self.lost = True
            return i
        if len(b) < 3:
            return 0
        t = chr(b[2])
        p = 3
        if t in 'ASFD':
            n = {'A': 2, 'S': 9, 'F': 2}.get(t)
            if t == 'D':
                if not self.d_len:
                    return 1
                n = self.d_len[0]
            if len(b) < p + n + 2:
                return 0
            body = bytes(b[2:p + n])
            if crc16(body) != b[p + n] | b[p + n + 1] << 8:
                self.bad += 1
                self.lost = True
                return 1
            if t == 'D':
                self.d_len.pop(0)
            if t == 'F':
                self._ask(144)
                self.last_y = -1
                with self.lock:
                    self.nframe = body[1] | body[2] << 8
                    self.shown = list(self.frame)
                    self.frames_in += 1
                    self.lock.notify_all()
            else:
                self.replies.put((t, body[1:]))
            return p + n + 2
        if t == 'L':
            if len(b) < 4:
                return 0
            y, p, x, px = b[3], 4, 0, []
            while x < W:
                if len(b) < p + 2:
                    return 0
                v = b[p] | b[p + 1] << 8
                p += 2
                k = 1
                if v & 0x8000:
                    if len(b) < p + 1:
                        return 0
                    k = b[p] + 1
                    p += 1
                px += [v & 0x7FFF] * k
                x += k
            if len(b) < p + 2:
                return 0
            if y >= H or x != W or crc16(bytes(b[2:p])) != b[p] | b[p + 1] << 8:
                self.bad += 1
                self.lost = True
                return 1
            self._ask(y)
            self.last_y = y
            self.frame[y * W:(y + 1) * W] = px
            self.lines_in += 1
            return p + 2
        self.bad += 1
        self.lost = True
        return 1

    def _ask(self, y):
        # a good line y (144: the frame's end) after a loss: the lines since the
        # last good one may be the lost ones
        if not self.lost:
            return
        self.lost = False
        lo = self.last_y + 1
        spans = [(lo, y - 1)] if y > lo else [(lo, H - 1), (0, y - 1)] if y < lo else []
        for y0, y1 in spans:
            if y0 <= y1 and self.on_lost:
                self.on_lost(y0, min(y1, H - 1))
                self.resent += 1


def rgb(v):
    r, g, bl = v & 31, v >> 5 & 31, v >> 10 & 31
    return (r << 3 | r >> 2, g << 3 | g >> 2, bl << 3 | bl >> 2)


def write_png(fn, frame):
    raw = b''.join(b'\0' + bytes(c for v in frame[y * W:(y + 1) * W] for c in rgb(v)) for y in range(H))
    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xFFFFFFFF)
    open(fn, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) +
                         chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def read_png(fn):
    d = open(fn, 'rb').read()
    i, idat, plte = 8, b'', None
    while i < len(d):
        n, t = struct.unpack('>I4s', d[i:i + 8])
        c = d[i + 8:i + 8 + n]
        i += 12 + n
        if t == b'IHDR':
            w, h, bd, ct = struct.unpack('>IIBB', c[:10])
        elif t == b'PLTE':
            plte = c
        elif t == b'IDAT':
            idat += c
    raw = zlib.decompress(idat)
    ch = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ct]
    bpp, stride = max(1, ch * bd // 8), (w * ch * bd + 7) // 8
    px, prev, p = [], bytearray(stride), 0
    for _ in range(h):
        f, line = raw[p], bytearray(raw[p + 1:p + 1 + stride])
        p += 1 + stride
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0
            up, ul = prev[x], prev[x - bpp] if x >= bpp else 0
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + up) & 255
            elif f == 3: line[x] = (line[x] + (a + up) // 2) & 255
            elif f == 4:
                pa, pb, pc = abs(up - ul), abs(a - ul), abs(a + up - 2 * ul)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else up if pb <= pc else ul)) & 255
        prev = line
        for x in range(w):
            if ct == 3:
                per = 8 // bd
                k = line[x] if bd == 8 else (line[x // per] >> (8 - bd * (x % per + 1))) & ((1 << bd) - 1)
                px.append(tuple(plte[k * 3:k * 3 + 3]))
            elif ct == 0:
                px.append((line[x],) * 3)
            else:
                px.append(tuple(line[x * ch:x * ch + 3]))
    return px


# ---- the serial port (Linux) ----
class Port:
    def __init__(self, dev, baud):
        import termios
        self.fd = os.open(dev, os.O_RDWR | os.O_NOCTTY)
        a = termios.tcgetattr(self.fd)
        speed = getattr(termios, 'B%d' % baud)
        a[0] = 0                                        # iflag
        a[1] = 0                                        # oflag
        a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        a[3] = 0                                        # lflag
        a[4] = a[5] = speed
        a[6][termios.VMIN] = 0
        a[6][termios.VTIME] = 1
        termios.tcsetattr(self.fd, termios.TCSANOW, a)
        termios.tcflush(self.fd, termios.TCIOFLUSH)
        self.wlock = threading.Lock()

    def read(self):
        return os.read(self.fd, 65536)

    def write(self, b):
        with self.wlock:
            while b:
                n = os.write(self.fd, b)
                b = b[n:]


class Board:
    def __init__(self, port, dec):
        self.port, self.dec = port, dec
        threading.Thread(target=self._rx, daemon=True).start()

    def _rx(self):
        while True:
            d = self.port.read()
            if d:
                self.dec.feed(d)

    def call(self, pkt, want, tries=4, timeout=0.5, d_len=None):
        for _ in range(tries):
            while not self.dec.replies.empty():
                self.dec.replies.get()
            if d_len is not None:
                self.dec.d_len = [d_len]
            self.port.write(pkt)
            if want is None:
                return None
            try:
                t, body = self.dec.replies.get(timeout=timeout)
            except queue.Empty:
                continue
            if t == want and (t != 'A' or body[0] == 0):
                return body
        raise IOError('the board did not answer %r' % pkt[2:3].decode())

    def status(self):
        b = self.call(packet('s'), 'S')
        return {'ready': bool(b[0] & 1), 'run': bool(b[0] & 2), 'frames': b[1] | b[2] << 8, 'rtc': bytes(b[3:9])}

    def read(self, addr, n):
        out = b''
        while len(out) < n:
            k = min(4096, n - len(out))
            out += self.call(packet('r', struct.pack('<IH', addr + len(out), k)), 'D',
                             timeout=0.5 + k * 12 / 2e5, d_len=k)
        return out


# ---- the page ----
PAGE = r'''<!doctype html><html><head><meta charset="utf-8"><title>Watch 1 GBC devkit</title>
<meta name="viewport" content="width=device-width,initial-scale=1">
<style>
:root{--bg:#101412;--panel:#1a201d;--fg:#e6efe9;--dim:#8fa197;--acc:#36d399}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font:14px/1.45 system-ui,sans-serif;
display:flex;flex-direction:column;align-items:center;gap:14px;padding:24px 16px}
h1{font-size:15px;font-weight:600;letter-spacing:.06em;text-transform:uppercase;color:var(--acc);margin:0}
.screen{background:#000;padding:12px;border-radius:18px;box-shadow:0 0 0 1px #2a332e,0 12px 40px #0008}
canvas{display:block;width:min(640px,calc(100vw - 56px));aspect-ratio:160/144;image-rendering:pixelated}
.row{display:flex;gap:18px;flex-wrap:wrap;justify-content:center;color:var(--dim);font-variant-numeric:tabular-nums}
.keys{display:grid;grid-template-columns:auto auto;gap:2px 12px;background:var(--panel);padding:10px 14px;border-radius:10px}
kbd{font:12px ui-monospace,monospace;background:#26302b;border-radius:4px;padding:1px 6px;color:var(--fg)}
.on{color:var(--acc)}button{font:inherit;background:var(--acc);color:#06120c;border:0;border-radius:8px;padding:7px 14px;cursor:pointer}
button:disabled{opacity:.5;cursor:default}
</style></head><body>
<h1 id="t">Watch 1 · GBC on the devkit</h1>
<div class="screen"><canvas id="c" width="160" height="144"></canvas></div>
<div class="row"><span id="fps">– fps</span><span id="ln"></span><span id="st"></span></div>
<div class="row"><div class="keys" id="keys"></div><div style="display:flex;flex-direction:column;gap:8px;justify-content:center">
<button id="save">Save now</button><button id="quit">Save and quit</button></div></div>
<script>
const NAMES=['Right','Left','Up','Down','A','B','Select','Start'];
const MAP={ArrowRight:0,ArrowLeft:1,ArrowUp:2,ArrowDown:3,KeyX:4,KeyZ:5,Backspace:6,ShiftRight:6,Enter:7};
const LABEL={0:'→',1:'←',2:'↑',3:'↓',4:'X',5:'Z',6:'Backspace',7:'Enter'};
const c=document.getElementById('c').getContext('2d'),img=c.createImageData(160,144);
let kb=0,pad=0,sent=-1,since=0,times=[];
const keys=document.getElementById('keys');
NAMES.forEach((n,i)=>{keys.insertAdjacentHTML('beforeend',`<span id="k${i}">${n}</span><kbd>${LABEL[i]}</kbd>`)});
function push(){const m=kb|pad;if(m!==sent){sent=m;fetch('/keys',{method:'POST',body:String(m)}).catch(()=>{});
 NAMES.forEach((_,i)=>document.getElementById('k'+i).className=m>>i&1?'on':'')}}
addEventListener('keydown',e=>{if(e.code in MAP){e.preventDefault();kb|=1<<MAP[e.code];push()}});
addEventListener('keyup',e=>{if(e.code in MAP){e.preventDefault();kb&=~(1<<MAP[e.code]);push()}});
addEventListener('blur',()=>{kb=0;push()});
function poll(){const g=[...(navigator.getGamepads?navigator.getGamepads():[])].find(x=>x);let m=0;
 if(g){const b=i=>g.buttons[i]&&g.buttons[i].pressed,ax=g.axes||[];
  if(b(15)||ax[0]>.5)m|=1;if(b(14)||ax[0]<-.5)m|=2;if(b(12)||ax[1]<-.5)m|=4;if(b(13)||ax[1]>.5)m|=8;
  if(b(1))m|=16;if(b(0))m|=32;if(b(8))m|=64;if(b(9))m|=128}
 if(m!==pad){pad=m;push()}requestAnimationFrame(poll)}
requestAnimationFrame(poll);
async function frames(){for(;;){try{const r=await fetch('/frame?since='+since);if(r.status===200){
 since=+r.headers.get('X-Frame');const d=new Uint8Array(await r.arrayBuffer()),p=img.data;
 for(let i=0,j=0;i<23040;i++,j+=4){const v=d[2*i]|d[2*i+1]<<8,R=v&31,G=v>>5&31,B=v>>10&31;
  p[j]=R<<3|R>>2;p[j+1]=G<<3|G>>2;p[j+2]=B<<3|B>>2;p[j+3]=255}
 c.putImageData(img,0,0);const t=performance.now();times.push(t);while(times[0]<t-2000)times.shift();
 document.getElementById('fps').textContent=(times.length/2).toFixed(1)+' fps'}}catch(e){await new Promise(r=>setTimeout(r,500))}}}
frames();
async function status(){try{const s=await (await fetch('/status')).json();document.getElementById('t').textContent='Watch 1 · '+s.title;
 document.getElementById('ln').textContent=s.lines+' lines, '+s.bad+' bad packets, '+s.resent+' resends';document.getElementById('st').textContent=s.msg}catch(e){}
 setTimeout(status,1000)}status();
for(const id of['save','quit'])document.getElementById(id).onclick=async e=>{e.target.disabled=true;
 await fetch('/'+id,{method:'POST'}).catch(()=>{});e.target.disabled=false};
</script></body></html>'''


def serve(port_no, dec, info, on_keys=None, on_save=None, on_quit=None):
    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def _send(self, code, body, ctype, extra=None):
            self.send_response(code)
            self.send_header('Content-Type', ctype)
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Cache-Control', 'no-store')
            for k, v in (extra or {}).items():
                self.send_header(k, v)
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            if self.path == '/':
                self._send(200, PAGE.encode(), 'text/html; charset=utf-8')
            elif self.path.startswith('/frame'):
                since = int(self.path.split('since=')[-1]) if 'since=' in self.path else 0
                with dec.lock:
                    dec.lock.wait_for(lambda: dec.shown is not None and dec.frames_in != since, timeout=1.0)
                    if dec.shown is None or dec.frames_in == since:
                        return self._send(204, b'', 'text/plain')
                    body, n = struct.pack('<%dH' % (W * H), *dec.shown), dec.frames_in
                self._send(200, body, 'application/octet-stream', {'X-Frame': str(n)})
            elif self.path == '/status':
                s = dict(info, lines=dec.lines_in, bad=dec.bad, resent=dec.resent)
                self._send(200, json.dumps(s).encode(), 'application/json')
            else:
                self._send(404, b'', 'text/plain')

        def do_POST(self):
            n = int(self.headers.get('Content-Length') or 0)
            body = self.rfile.read(n)
            if self.path == '/keys' and on_keys:
                on_keys(int(body or b'0') & 0xFF)
            elif self.path == '/save' and on_save:
                on_save()
            elif self.path == '/quit' and on_quit:
                threading.Thread(target=on_quit, daemon=True).start()
            self._send(200, b'ok', 'text/plain')

    srv = http.server.ThreadingHTTPServer(("127.0.0.1", port_no), Handler)
    srv.daemon_threads = True
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    print('open http://localhost:%d' % port_no)
    return srv


def cmd_play(a):
    rom = open(a.rom, 'rb').read()
    sav = a.save or os.path.splitext(a.rom)[0] + '.sav'
    save = open(sav, 'rb').read() if os.path.exists(sav) else None
    dec = Decoder()
    board = Board(Port(a.port, a.baud), dec)
    dec.on_lost = lambda y0, y1: board.port.write(packet('z', bytes([y0, y1])))
    info = {'title': title(rom), 'msg': 'starting'}
    st = board.status()
    if not st['ready']:
        raise SystemExit('the board answers but its SDRAM is not ready')
    t0 = time.time()
    pk = start_packets(rom, save)
    if a.no_upload:
        pk = [p for p in pk if p[0][2:3] != b'w' or struct.unpack('<I', p[0][5:9])[0] >= 0x800000]
    for i, (p, want) in enumerate(pk):
        board.call(p, want)
        if i % 64 == 0:
            info['msg'] = 'loading %d%%' % (100 * i // len(pk))
            print('\r' + info['msg'], end='', flush=True)
    print('\rloaded %s (%d KB%s) in %.1f s' % (title(rom), len(rom) // 1024, ', with its save' if save else '',
                                                time.time() - t0))
    n = ram_bytes(rom)
    lock = threading.Lock()
    keys = {'m': 0, 'sent': -1, 't': 0}

    def on_keys(m):
        keys['m'] = m
        if m != keys['sent']:
            board.call(packet('b', bytes([m])), None)
            keys['sent'], keys['t'] = m, time.time()

    def do_save(stop=False):
        if not n:
            if stop:
                board.call(packet('c', bytes(4)), 'A')      # the picture stops with the core
            info['msg'] = 'no save on this cartridge'
            return
        with lock:
            tail = b''
            if rtc_cart(rom):
                tail = board.status()['rtc'] + int(time.time() * 1000).to_bytes(8, 'little')
            if stop:
                board.call(packet('c', bytes(4)), 'A')
            data = board.read(0x800000, n)
            open(sav + '.tmp', 'wb').write(data + tail)
            os.replace(sav + '.tmp', sav)
            info['msg'] = 'saved %s at %s' % (os.path.basename(sav), time.strftime('%H:%M:%S'))
            print(info['msg'])

    done = threading.Event()

    def on_quit():
        do_save(stop=True)
        done.set()

    serve(a.http, dec, info, on_keys, do_save, on_quit)
    info['msg'] = 'running'
    last_save = time.time()
    # a kill stops the game like Ctrl+C: the save is kept and the picture
    # stops before the port closes (the Dock's USB chip locks up when its
    # buffer fills with nobody reading)
    signal.signal(signal.SIGTERM, lambda *a: (_ for _ in ()).throw(KeyboardInterrupt()))
    try:
        while not done.wait(0.2):
            if time.time() - keys['t'] > 0.25:      # the buttons again: lost ones, and the board's keep-alive
                board.call(packet('b', bytes([keys['m']])), None)
                keys['t'] = time.time()
            if time.time() - last_save > 60:
                do_save()
                last_save = time.time()
    except KeyboardInterrupt:
        on_quit()


def cmd_script(a):
    rom = open(a.rom, 'rb').read()
    save = open(a.save, 'rb').read() if a.save else None
    out = bytearray()
    pk = [p for p, _ in start_packets(rom, save)] + [packet('r', struct.pack('<IH', 0x100, 80)), packet('s')]
    for i, p in enumerate(pk):
        # the PC waits for each answer: give the board time for the reply
        gap = 0 if i == 0 else 36 * 300
        out += struct.pack('<IH', gap, len(p)) + p
    open(a.o, 'wb').write(out)
    print('%d commands, %d bytes' % (len(pk), len(out)))


def load_dump(fn):
    return bytes(int(l, 16) for l in open(fn) if l.strip())


def cmd_decode(a):
    dec = Decoder()
    if a.rom:
        dec.d_len = [80]
    dec.feed(load_dump(a.file))
    reps = []
    while not dec.replies.empty():
        reps.append(dec.replies.get())
    print('%d lines, %d frames, %d bad packets, replies: %s' % (
        dec.lines_in, dec.frames_in, dec.bad, ' '.join(t + ('' if t != 'A' else str(b[0])) for t, b in reps)))
    ok = dec.bad == 0 and dec.shown is not None
    if a.rom:
        rom = open(a.rom, 'rb').read()
        d = [b for t, b in reps if t == 'D']
        good = bool(d) and d[0] == rom[0x100:0x150]
        print('read-back of the ROM header: %s' % ('ok' if good else 'WRONG'))
        ok &= good
        nacks = [b for t, b in reps if t == 'A' and b[0] != 0]
        if nacks:
            print('%d commands refused' % len(nacks))
            ok = False
    if dec.shown is None:
        print('no frame')
        sys.exit(1)
    if a.png:
        write_png(a.png, dec.shown)
    if a.check:
        ref, bad = read_png(a.check), 0
        for i, v in enumerate(dec.shown):
            r, g, b = ref[i][:3]
            if (v & 31, v >> 5 & 31, v >> 10 & 31) != (r >> 3, g >> 3, b >> 3):
                if bad < 4:
                    print('pixel %d,%d: %04x, want %02x%02x%02x' % (i % W, i // W, v, r, g, b))
                bad += 1
        print('frame %d against %s: %s' % (dec.nframe, os.path.basename(a.check),
                                           'PASS' if not bad else '%d pixels differ' % bad))
        ok &= bad == 0
    sys.exit(0 if ok else 1)


def cmd_replay(a):
    dec = Decoder()
    data = load_dump(a.file)
    serve(a.http, dec, {'title': 'replay of ' + os.path.basename(a.file), 'msg': 'replay'})
    while True:                                     # at about 2 Mbaud, over and over
        for i in range(0, len(data), 1024):
            dec.feed(data[i:i + 1024])
            time.sleep(1024 / 2e5)
        time.sleep(2)
        dec.d_len, dec.frame = [], [0] * (W * H)


def main():
    ap = argparse.ArgumentParser(description='Watch 1 GBC core on the Tang Primer 25K, from a PC')
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('play')
    p.add_argument('rom')
    p.add_argument('--save')
    p.add_argument('--port', default='/dev/ttyUSB1')
    p.add_argument('--baud', type=int, default=2000000)
    p.add_argument('--http', type=int, default=8770)
    p.add_argument('--no-upload', action='store_true')
    p = sub.add_parser('script')
    p.add_argument('rom')
    p.add_argument('-o', required=True)
    p.add_argument('--save')
    p = sub.add_parser('decode')
    p.add_argument('file')
    p.add_argument('--png')
    p.add_argument('--check')
    p.add_argument('--rom')
    p = sub.add_parser('replay')
    p.add_argument('file')
    p.add_argument('--http', type=int, default=8770)
    a = ap.parse_args()
    {'play': cmd_play, 'script': cmd_script, 'decode': cmd_decode, 'replay': cmd_replay}[a.cmd](a)


if __name__ == '__main__':
    main()
