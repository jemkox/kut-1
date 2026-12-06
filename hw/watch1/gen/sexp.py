"""sexp.py — just enough S-expression reading to lift symbols out of KiCad's
libraries and list their pins (watch1 schematic generator)."""
import re

KICAD_SYMBOLS = "/usr/share/kicad/symbols"


def _block(text, start):
    """the balanced (...) starting at text[start]"""
    depth, i, n, instr = 0, start, len(text), False
    while i < n:
        c = text[i]
        if instr:
            if c == "\\":
                i += 1
            elif c == '"':
                instr = False
        elif c == '"':
            instr = True
        elif c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
        i += 1
    raise ValueError("unbalanced")


def lib_symbol(lib, name):
    """a symbol's text from a KiCad library, with an `extends` resolved"""
    text = open(f"{KICAD_SYMBOLS}/{lib}.kicad_sym", encoding="utf-8").read()
    m = re.search(r'\n\t\(symbol "%s"' % re.escape(name), text)
    if not m:
        raise KeyError(f"{lib}:{name}")
    blk = _block(text, m.start() + 2)
    ext = re.search(r'\(extends "([^"]+)"\)', blk)
    if ext:
        base = lib_symbol(lib, ext.group(1))
        # the base's units under this name, with this symbol's properties
        props = re.findall(r'\n\t\t\(property .*?\n\t\t\)', blk, re.S)
        body = re.sub(r'\n\t\t\(property .*?\n\t\t\)', "", base, flags=re.S)
        body = body.replace(f'(symbol "{ext.group(1)}"', f'(symbol "{name}"', 1)
        body = body.replace(f'"{ext.group(1)}_', f'"{name}_')
        head = body.index("\n", body.index("(symbol"))
        blk = body[:head] + "".join(props) + body[head:]
    return blk


PIN_RE = re.compile(
    r'\(pin (\w+) \w+\s*\(at ([-\d.]+) ([-\d.]+) ([-\d.]+)\)\s*\(length ([-\d.]+)\)(\s*\(hide yes\)|\s*hide)?'
    r'.*?\(name "([^"]*)".*?\(number "([^"]*)"', re.S)


def pins(sym_text, name):
    """[(unit, number, name, type, x, y, angle, hidden)] of a symbol"""
    out = []
    for m in re.finditer(r'\(symbol "%s_(\d+)_(\d+)"' % re.escape(name), sym_text):
        unit = int(m.group(1))
        sub = _block(sym_text, m.start())
        for p in PIN_RE.finditer(sub):
            out.append((unit, p.group(8), p.group(7), p.group(1), float(p.group(2)),
                        float(p.group(3)), float(p.group(4)), bool(p.group(6))))
    return out
