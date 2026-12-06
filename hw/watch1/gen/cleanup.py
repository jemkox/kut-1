#!/usr/bin/env python3
"""cleanup.py — remove the copper KiCad's DRC calls dangling: track stubs
with a free end and vias that join nothing (watch1 generator; after the
routers, before finish.py). Only what DRC itself names is touched. A stub
is cut back to the last via, pad or track end on it (a via in a track's
middle is a real joint), or deleted when nothing joins it; repeated until
none are left, and the unconnected count must stay where it was.

    python3 hw/watch1/gen/cleanup.py [board.kicad_pcb]
"""
import os
import re
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fix  # noqa: E402

PCB = sys.argv[1] if len(sys.argv) > 1 else os.path.normpath(os.path.join(HERE, "..", "watch1.kicad_pcb"))


def dangling(board):
    """(kind, x, y, net) of each dangling item, from a DRC report"""
    import tempfile
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    with tempfile.NamedTemporaryFile(suffix=".rpt", delete=False) as t:
        path = t.name
    pcbnew.WriteDRCReport(board, path, pcbnew.EDA_UNITS_MM, True)
    text = open(path, encoding="utf-8").read()
    os.remove(path)
    out = []
    for kind, block in re.findall(r"^\[(track_dangling|via_dangling)\][^\n]*\n(.*?)(?=^\[|\Z)", text, re.M | re.S):
        m = re.search(r"@\(([\d,.]+) mm, ([\d,.]+) mm\): (?:Track|Via) \[([^\]]+)\][^\n]*?(?:length ([\d,.]+) mm)?\n", block)
        if m:
            num = lambda s: float(s.replace(",", ".")) if s else None  # noqa: E731
            out.append((kind, num(m.group(1)), num(m.group(2)), m.group(3), num(m.group(4))))
    unc = int(re.search(r"Found (\d+) unconnected", text).group(1))
    return out, unc


def trim(board, t):
    """a track with a free end: cut it back to the last same-net via, pad
    or track end that lies on it, or delete it when nothing does"""
    net = t.GetNetname()
    s, e = t.GetStart(), t.GetEnd()

    def joined(p, me):
        for o in board.GetTracks():
            if o is me or o.GetNetname() != net:
                continue
            if o.GetClass() == "PCB_VIA":
                if (o.GetPosition() - p).EuclideanNorm() <= o.GetWidth(pcbnew.F_Cu) // 2:
                    return True
            elif o.IsOnLayer(t.GetLayer()) and p in (o.GetStart(), o.GetEnd()):
                return True
        for f in board.GetFootprints():
            for pd in f.Pads():
                if pd.GetNetname() == net and pd.IsOnLayer(t.GetLayer()) and pd.HitTest(p):
                    return True
        return False

    free_end, keep_end = (s, e) if not joined(s, t) else (e, s)
    d = free_end - keep_end
    L2 = d.x * d.x + d.y * d.y
    best = None                         # the joint on the track nearest the free end
    for o in board.GetTracks():
        if o is t or o.GetNetname() != net:
            continue
        pts = [o.GetPosition()] if o.GetClass() == "PCB_VIA" else \
              ([o.GetStart(), o.GetEnd()] if o.IsOnLayer(t.GetLayer()) else [])
        for q in pts:
            r = q - keep_end
            u = (r.x * d.x + r.y * d.y) / L2 if L2 else 0
            off = abs(r.x * d.y - r.y * d.x) / (L2 ** 0.5 or 1)
            if 0 < u < 1 and off < 1000 and (best is None or u > best[0]):
                best = (u, q)
    if best:
        if free_end == s:
            t.SetStart(best[1])
        else:
            t.SetEnd(best[1])
        return "trimmed"
    board.Delete(t)
    return "deleted"


def main():
    board = pcbnew.LoadBoard(PCB)
    found, unc0 = dangling(board)
    done = {"trimmed": 0, "deleted": 0}
    for _ in range(10):
        if not found:
            break
        for kind, x, y, net, length in found:
            for t in list(board.GetTracks()):
                # (a locked via is one planes.py put in a ball; dangling, it joins
                # nothing either: the ball's track left on the top layer)
                if t.GetNetname() != net or (t.IsLocked() and kind != "via_dangling"):
                    continue
                p = t.GetPosition() if kind == "via_dangling" else t.GetStart()
                if (kind == "via_dangling") == (t.GetClass() == "PCB_VIA") and \
                        abs(pcbnew.ToMM(p.x) - x) < 0.002 and abs(pcbnew.ToMM(p.y) - y) < 0.002 and \
                        (length is None or abs(pcbnew.ToMM(t.GetLength()) - length) < 0.002):
                    if kind == "via_dangling":
                        board.Delete(t)
                        done["deleted"] += 1
                    else:
                        done[trim(board, t)] += 1
                    break
        found, unc = dangling(board)
        if unc != unc0:
            raise SystemExit(f"cleanup left {unc} unconnected (was {unc0}): not saved")
    pcbnew.SaveBoard(PCB, board)
    print(f"{done['trimmed']} stubs trimmed, {done['deleted']} removed; {len(found)} dangling left; "
          f"{unc0} unconnected before and after")


if __name__ == "__main__":
    main()
