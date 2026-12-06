#!/usr/bin/env python3
"""w1view.py — load a program into the W1 SoC on the board (the boot loader,
as tools/w1load.py) and show what it sends back: its text on this terminal,
its picture in a browser page, and the keys from that page to the program.

  w1view.py build/doomb/doom_play.elf --port /dev/ttyUSB1 --baud 2000000
  w1view.py --no-load ...       watch a program that is already running
  w1view.py --size 240x160 ...  another picture size (the Gen 3 port's)

The picture protocol is doom/port_w1board.c's: packets 'W' '1', type,
length (2), payload, CRC-16 (CCITT-FALSE) of type..payload: 'P' palette,
'L' y step PackBits-pixels, 'F' frame fps*10. Keys go out as 'k' code
pressed; lost lines are asked for again with 'z' y0 y1; the page's button
sends 's' 1 or 2 (full or half resolution).
Only the Python standard library is used.
"""
import argparse, http.server, json, os, signal, sys, termios, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import w1load
from gbc_dev import crc16

W, H = 320, 200


class Stream:
    def __init__(self):
        self.buf = bytearray()
        self.pal = bytes(768)
        self.img = bytearray(W * H)                 # palette indices
        self.shown = None                           # RGB of the last frame
        self.nshown = 0
        self.fps10 = 0
        self.lines = self.bad = self.resent = 0
        self.lost, self.last_y, self.step = False, -1, 2
        self.on_lost = None
        self.lock = threading.Condition()

    def feed(self, data):
        self.buf += data
        while True:
            n = self._one()
            if not n:
                return
            del self.buf[:n]

    def _text(self, b):
        # the program's text; the rest of a damaged packet lands here too, so
        # only printable bytes are shown
        b = bytes(c for c in b if 32 <= c < 127 or c in (9, 10, 13))
        sys.stdout.write(b.decode('ascii'))
        sys.stdout.flush()

    def _one(self):
        b = self.buf
        i = b.find(b'W1')
        if i < 0:
            keep = 1 if b[-1:] == b'W' else 0
            if len(b) > keep:
                self._text(bytes(b[:len(b) - keep]))
            return len(b) - keep
        if i:
            self._text(bytes(b[:i]))
            return i
        if len(b) < 5:
            return 0
        t, n = chr(b[2]), b[3] | b[4] << 8
        if t not in 'PLF' or n > 2048:
            self._text(b'W')                         # text that happens to hold "W1"
            return 1
        if len(b) < 7 + n:
            return 0
        body = bytes(b[5:5 + n])
        if crc16(bytes(b[2:5 + n])) != b[5 + n] | b[6 + n] << 8:
            self.bad += 1
            self.lost = True
            return 1
        if t == 'P' and n == 768:
            self.pal = body
        elif t == 'L':
            self._line(body)
        elif t == 'F':
            self._ask(H)
            self.last_y = -1
            self.fps10 = body[2] | body[3] << 8 if n >= 4 else 0
            p = self.pal
            rgb = bytearray(W * H * 3)
            for k, v in enumerate(self.img):
                rgb[3 * k:3 * k + 3] = p[3 * v:3 * v + 3]
            with self.lock:
                self.shown, self.nshown = bytes(rgb), self.nshown + 1
                self.lock.notify_all()
        return 7 + n

    def _line(self, body):
        y, step = body[0], body[1] or 1
        px, i = bytearray(), 2
        while i < len(body):
            c = body[i]; i += 1
            if c < 128:
                px += body[i:i + c + 1]; i += c + 1
            else:
                px += bytes([body[i]]) * (c - 126); i += 1
        if len(px) != W // step or y >= H // step:
            self.bad += 1
            self.lost = True
            return
        self._ask(y)
        self.last_y, self.step = y, step
        self.lines += 1
        for r in range(step):
            row = (y * step + r) * W
            for x, v in enumerate(px):
                for c in range(step):
                    self.img[row + x * step + c] = v

    def _ask(self, y):
        # a good line y (H: the frame's end) after a loss: ask again for the
        # lines since the last good one (in the program's line numbers)
        if not self.lost:
            return
        self.lost = False
        top = H // self.step
        y = min(y, top)
        lo = self.last_y + 1
        spans = [(lo, y - 1)] if y > lo else [(lo, top - 1), (0, y - 1)] if y < lo else []
        for y0, y1 in spans:
            if y0 <= y1 and self.on_lost:
                self.on_lost(y0, y1)
                self.resent += 1


# Doom's key codes (doom/src/doomkeys.h) for the browser's KeyboardEvent.code
KEYS = {'ArrowLeft': 0xac, 'ArrowRight': 0xae, 'ArrowUp': 0xad, 'ArrowDown': 0xaf,
        'ControlLeft': 0xa3, 'ControlRight': 0xa3, 'Space': 0xa2, 'ShiftLeft': 0x80 + 0x36,
        'ShiftRight': 0x80 + 0x36, 'AltLeft': 0x80 + 0x38, 'Comma': 0xa0, 'Period': 0xa1,
        'Enter': 13, 'Escape': 27, 'Tab': 9, 'Backspace': 0x7f, 'KeyY': ord('y'), 'KeyN': ord('n'),
        # the Gen 3 port's buttons: X = A, Z = B, A = L, S = R
        'KeyX': ord('x'), 'KeyZ': ord('z'), 'KeyA': ord('a'), 'KeyS': ord('s'),
        **{'Digit%d' % d: ord(str(d)) for d in range(10)}}

PAGE = r'''<!doctype html><html><head><meta charset="utf-8"><title>W1 board viewer</title>
<meta name="viewport" content="width=device-width,initial-scale=1">
<style>
:root{--bg:#131110;--panel:#1f1b19;--fg:#efe8e2;--dim:#a2958b;--acc:#e0583a}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font:14px/1.45 system-ui,sans-serif;
display:flex;flex-direction:column;align-items:center;gap:14px;padding:24px 16px}
h1{font-size:15px;font-weight:600;letter-spacing:.06em;text-transform:uppercase;color:var(--acc);margin:0}
canvas{display:block;width:min(960px,calc(100vw - 32px));aspect-ratio:%ASPECT%;image-rendering:pixelated;background:#000;
border-radius:8px;box-shadow:0 0 0 1px #3a322d,0 12px 40px #0008}
.row{display:flex;gap:18px;flex-wrap:wrap;justify-content:center;color:var(--dim);font-variant-numeric:tabular-nums}
.keys{display:grid;grid-template-columns:auto auto;gap:2px 12px;background:var(--panel);padding:10px 14px;border-radius:10px}
kbd{font:12px ui-monospace,monospace;background:#2e2723;border-radius:4px;padding:1px 6px;color:var(--fg)}
button{font:inherit;background:var(--acc);color:#1a0d08;border:0;border-radius:8px;padding:5px 12px;cursor:pointer}
</style></head><body>
<h1>Watch 1 · RISC-V SoC on the board</h1>
<canvas id="c" width="%W%" height="%H%" tabindex="0"></canvas>
<div class="row"><span id="fps">–</span><span id="cpu"></span><span id="ln"></span>
<button id="res" type="button">Full resolution</button></div>
<div class="keys">
<kbd>arrows</kbd><span>move, turn</span><kbd>Ctrl</kbd><span>fire</span><kbd>Space</kbd><span>use, open</span>
<kbd>Shift</kbd><span>run</span><kbd>Alt</kbd><span>strafe</span><kbd>, .</kbd><span>strafe left, right</span>
<kbd>1-7</kbd><span>weapons</span><kbd>Enter Esc</kbd><span>menu</span><kbd>Y N</kbd><span>answers</span></div>
<script>
const c=document.getElementById('c'),x=c.getContext('2d'),img=x.createImageData(%W%,%H%);let since=0,times=[];
const MAP=%KEYS%;const down=new Set();
function key(e,p){if(!(e.code in MAP))return;e.preventDefault();if(p&&down.has(e.code))return;
 p?down.add(e.code):down.delete(e.code);fetch('/key',{method:'POST',body:MAP[e.code]+' '+(p?1:0)}).catch(()=>{})}
addEventListener('keydown',e=>key(e,1));addEventListener('keyup',e=>key(e,0));
addEventListener('blur',()=>{for(const k of down)fetch('/key',{method:'POST',body:MAP[k]+' 0'});down.clear()});
async function frames(){for(;;){try{const r=await fetch('/frame?since='+since);if(r.status===200){
 since=+r.headers.get('X-Frame');const d=new Uint8Array(await r.arrayBuffer()),p=img.data;
 for(let i=0,j=0;i<64000;i++,j+=4){p[j]=d[3*i];p[j+1]=d[3*i+1];p[j+2]=d[3*i+2];p[j+3]=255}
 x.putImageData(img,0,0);const t=performance.now();times.push(t);while(times[0]<t-2000)times.shift();
 document.getElementById('fps').textContent=(times.length/2).toFixed(1)+' fps shown'}}catch(e){await new Promise(r=>setTimeout(r,500))}}}
async function status(){try{const s=await (await fetch('/status')).json();
 document.getElementById('cpu').textContent='game '+(s.fps10/10).toFixed(1)+' fps on the CPU';
 document.getElementById('ln').textContent=(s.step===1?'%W% x %H%':'%W2% x %H2%')+', '+s.lines+' lines, '+s.bad+' bad packets, '+s.resent+' resends';
 step=s.step;rb.textContent=step===2?'Full resolution':'Half resolution'}catch(e){}
 setTimeout(status,1000)}
let step=2;const rb=document.getElementById('res');
rb.onclick=()=>{fetch('/res',{method:'POST',body:String(step===2?1:2)}).catch(()=>{});c.focus()};
frames();status();c.focus();
</script></body></html>'''


def serve(port_no, st, send):
    pw, ph = W, globals()['H']           # (the handler class below is also called H)
    page = (PAGE.replace('%KEYS%', json.dumps(KEYS)).replace('%ASPECT%', '%d/%d' % (pw, ph))
            .replace('%W2%', str(pw // 2)).replace('%H2%', str(ph // 2))
            .replace('%W%', str(pw)).replace('%H%', str(ph))).encode()

    class H(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def _send(self, code, body, ctype, extra=None):
            self.send_response(code)
            self.send_header('Content-Type', ctype)
            self.send_header('Cache-Control', 'no-store')
            for k, v in (extra or {}).items():
                self.send_header(k, v)
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            if self.path == '/':
                self._send(200, page, 'text/html; charset=utf-8')
            elif self.path.startswith('/frame'):
                since = int(self.path.split('since=')[-1]) if 'since=' in self.path else 0
                with st.lock:
                    st.lock.wait_for(lambda: st.shown is not None and st.nshown != since, timeout=1.0)
                    if st.shown is None or st.nshown == since:
                        return self._send(204, b'', 'text/plain')
                    body, n = st.shown, st.nshown
                self._send(200, body, 'application/octet-stream', {'X-Frame': str(n)})
            elif self.path == '/status':
                s = {'fps10': st.fps10, 'lines': st.lines, 'bad': st.bad, 'resent': st.resent, 'step': st.step}
                self._send(200, json.dumps(s).encode(), 'application/json')
            else:
                self._send(404, b'', 'text/plain')

        def do_POST(self):
            body = self.rfile.read(int(self.headers.get('Content-Length') or 0)).decode()
            if self.path == '/key':
                code, p = (int(v) for v in body.split())
                send(bytes([ord('k'), code & 0xFF, p & 1]))
            elif self.path == '/res' and body.strip() in ('1', '2'):
                send(bytes([ord('s'), int(body)]))        # the program switches at its next frame
            self._send(204, b'', 'text/plain')

    srv = http.server.ThreadingHTTPServer(('127.0.0.1', port_no), H)
    threading.Thread(target=srv.serve_forever, daemon=True).start()


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('program', nargs='?')
    ap.add_argument('--port', default='/dev/ttyUSB1')
    ap.add_argument('--baud', type=int, default=2000000)
    ap.add_argument('--http', type=int, default=8771)
    ap.add_argument('--no-load', action='store_true')
    ap.add_argument('--size', default='320x200', help='the picture, WxH (the Gen 3 port: 240x160)')
    a = ap.parse_args()
    global W, H
    W, H = (int(v) for v in a.size.lower().split('x'))

    fd = w1load.open_serial(a.port, a.baud)
    wlock = threading.Lock()

    def send(b):
        with wlock:
            os.write(fd, b)

    if not a.no_load:
        addr, img, entry = w1load.elf_image(open(a.program, 'rb').read())
        pkt = w1load.packet(addr, img, entry)
        print('waiting for the loader (press S2 on the board if nothing happens)', file=sys.stderr)
        seen, t0 = b'', time.time()
        while b'ready' not in seen and time.time() - t0 < 10:
            seen = (seen + w1load.read_some(fd, 0.2))[-256:]
        t0 = time.time()
        for k in range(0, len(pkt), 4096):
            send(pkt[k:k + 4096])
            if k % (256 * 1024) == 0:
                print('\rloading %d%%' % (100 * k // len(pkt)), end='', file=sys.stderr, flush=True)
        termios.tcdrain(fd)
        print('\rloaded %d KB in %.1f s' % (len(img) // 1024, time.time() - t0), file=sys.stderr)

    st = Stream()
    st.on_lost = lambda y0, y1: send(bytes([ord('z'), y0, y1]))
    serve(a.http, st, send)
    print('open http://localhost:%d' % a.http, file=sys.stderr)
    # Ctrl+C or a kill: stop the program's picture and read until the line is
    # quiet before closing, or the Dock's USB chip may lock up (it does once
    # its buffer is full with nobody reading)
    signal.signal(signal.SIGTERM, lambda *a: (_ for _ in ()).throw(KeyboardInterrupt()))
    alive = 0
    try:
        while True:
            d = w1load.read_some(fd, 0.05)
            if d:
                st.feed(d)
            if time.time() - alive > 0.1:           # the program streams only while this comes
                send(b'.')
                alive = time.time()
    except KeyboardInterrupt:
        send(b'q')
        t0 = time.time()
        while time.time() - t0 < 3 and w1load.read_some(fd, 0.3):
            pass


if __name__ == '__main__':
    main()
