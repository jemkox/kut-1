"""jlc_rot.py — KiCad's part angles turned into JLCPCB's.

JLCPCB's machine turns a part from the way LCSC's own footprint is drawn, and
many of those drawings start at another angle than ours. With KiCad's angles as
they are, 15 parts of the main board and the flex's microphones would show up
turned by 90, 180 or 270 degrees in the placement preview (found 2026-12-29).

lcsc_pads.json holds the pads of LCSC's footprints (saved from the EasyEDA editor
on 2026-12-25). angle() finds the turn that puts them on ours, by pad number;
check() then lays every part of the finished placement file on the board's pads.
"""
import json
import math
import os

import pcbnew

PADS = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "lcsc_pads.json")))
# LCSC numbers this socket's contacts from the other end: contact n is their 32-n
RENUMBER = {"C9900051647": lambda n: str(32 - int(n)) if n.isdigit() else n}
LIMIT = 0.35      # mm, worst pad centre: land patterns differ a little


def turn(x, y, deg):
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return x * c - y * s, x * s + y * c


def seen(fp):
    """pad centres round the part's origin as the placing head sees them: y up,
    from the part's own side of the board"""
    o, back, out = fp.GetPosition(), fp.IsFlipped(), {}
    for p in fp.Pads():
        if p.GetNumber():
            q = p.GetPosition()
            x, y = pcbnew.ToMM(q.x - o.x), -pcbnew.ToMM(q.y - o.y)
            out.setdefault(p.GetNumber(), []).append((-x if back else x, y))
    return {n: v[0] for n, v in out.items() if len(v) == 1}


def fit(fp, code, deg):
    ours, lib, f = seen(fp), {}, RENUMBER.get(code, lambda n: n)
    for n, x, y in PADS[code]["pads"]:
        lib.setdefault(f(n), []).append(turn(x, y, deg))
    both = [n for n in ours if n in lib and len(lib[n]) == 1]
    if len(both) < 2:
        raise SystemExit(f"{fp.GetReference()} {code}: no common pads")
    dx = sum(ours[n][0] - lib[n][0][0] for n in both) / len(both)
    dy = sum(ours[n][1] - lib[n][0][1] for n in both) / len(both)
    return max(math.hypot(ours[n][0] - lib[n][0][0] - dx, ours[n][1] - lib[n][0][1] - dy) for n in both)


def angle(fp, code):
    """JLCPCB's angle, or None when LCSC's drawing is not on file (then the
    caller keeps KiCad's: only two-pad parts, right either way round)"""
    if code not in PADS:
        if len({p.GetNumber() for p in fp.Pads() if p.GetNumber()}) > 2:
            raise SystemExit(f"{fp.GetReference()} {code}: LCSC's footprint is missing in lcsc_pads.json")
        return None
    err, deg = min((round(fit(fp, code, d), 3), d) for d in (0, 90, 180, 270))
    if err > LIMIT:
        raise SystemExit(f"{fp.GetReference()} {code}: worst pad {err} mm off at {deg} degrees")
    return float(deg)


def correct(board_file, rows, code_of):
    """rows: placement rows (Designator, Rotation, ...), changed in place"""
    board = pcbnew.LoadBoard(board_file)
    fps, turned, unknown = {f.GetReference(): f for f in board.GetFootprints()}, [], []
    for r in rows:
        ref = r["Designator"]
        fp, code = fps[ref], code_of[ref]
        a = angle(fp, code)
        old = float(r["Rotation"]) % 360
        if a is None:
            unknown.append(ref)
            continue
        if len(PADS[code]["pads"]) > 2 and a != old:
            turned.append(f"{ref} {old:.0f}->{a:.0f}")
        r["Rotation"] = f"{a:.1f}"
        assert fit(fp, code, float(r["Rotation"])) <= LIMIT
    print(f"JLCPCB angles: {len(rows) - len(unknown)} parts laid on their pads; turned: {', '.join(turned)}; "
          f"no drawing on file (two pads): {', '.join(unknown) or 'none'}")
