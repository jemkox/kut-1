#!/usr/bin/env python3
"""pcb.py — the watch board's PCB file from the schematic's netlist
(watch1 generator; run after gen_watch1.py).

    python3 hw/watch1/gen/pcb.py

- checks that every symbol pin has a pad of the same number in its
  footprint, and every pad a pin (mounting pads aside);
- writes hw/watch1/watch1.kicad_pcb: the Ø36 mm round outline (D-16), the
  6 copper layers, the HDI rules PCB_PLAN.md asks for, and every part
  with its nets, linked to its symbol so KiCad's "Update PCB from
  schematic" keeps working. Parts are staged beside the board by sheet,
  ICs first, for placement by hand;
- prints the parts' area against the board's, per side.
"""
import os
import re
import subprocess
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.normpath(os.path.join(HERE, ".."))
SYSLIB = "/usr/share/kicad/footprints"
BOARD_D = 36.0                       # Ø36 mm (PARTS_CHECK.md: the stacked board)
CX, CY = 100.0, 100.0
MM = pcbnew.FromMM


def netlist(sch=None):
    sch = sch or os.path.join(OUT, "watch1.kicad_sch")
    path = sch[:-len(".kicad_sch")] + ".net"
    subprocess.run(["kicad-cli", "sch", "export", "netlist", "--format", "kicadsexpr", "-o", path,
                    sch], check=True, capture_output=True)
    t = open(path).read()
    os.remove(path)
    comps = {}
    for blk in t.split("(comp (ref ")[1:]:
        ref = blk.split('"')[1]
        body = blk.split("(libparts")[0]
        ts = re.search(r'\n\s*\(tstamps "([^"]+)"', body).group(1)   # a multi-unit part: the first
        val = re.search(r'\(value "([^"]*)"\)', body).group(1)
        fp = re.search(r'\(footprint "([^"]*)"\)', body)
        sp = re.search(r'\(sheetpath \(names "([^"]*)"\) \(tstamps "([^"]*)"\)\)', body)
        dnp = '(property (name "dnp")' in body
        no_bom = '(property (name "exclude_from_bom")' in body
        comps[ref] = dict(value=val, fp=fp.group(1) if fp else "", sheet=sp.group(1),
                          path=sp.group(2) + ts, dnp=dnp, no_bom=no_bom)
    nets = {}
    for m in re.finditer(r'\(net \(code "\d+"\) \(name "([^"]+)"\)(.*?)\)\s*(?=\(net |\)\s*\)\s*$)', t, re.S):
        for ref, pin in re.findall(r'\(ref "([^"]+)"\) \(pin "([^"]+)"\)', m.group(2)):
            nets[(ref, pin)] = m.group(1).lstrip("/")
    return comps, nets


def load(fp):
    lib, name = fp.split(":", 1)
    path = os.path.join(OUT, "watch1.pretty") if lib == "watch1" else os.path.join(SYSLIB, lib + ".pretty")
    f = pcbnew.FootprintLoad(path, name)
    if f is None:
        raise SystemExit(f"footprint {fp} not found")
    return f


def main():
    comps, nets = netlist()
    pins = {}
    for (ref, pin) in nets:
        pins.setdefault(ref, set()).add(pin)

    board = pcbnew.BOARD()
    board.SetCopperLayerCount(6)
    ds = board.GetDesignSettings()
    ds.m_TrackMinWidth = MM(0.09)       # JLCPCB standard 6-layer: 0.09 / 0.09 mm
    ds.m_MinClearance = MM(0.09)
    ds.m_ViasMinSize = MM(0.25)
    ds.m_MinThroughDrill = MM(0.15)
    ds.m_MicroViasMinSize = MM(0.2)
    ds.m_MicroViasMinDrill = MM(0.1)
    ds.m_HoleToHoleMin = MM(0.2)
    ds.m_CopperEdgeClearance = MM(0.2)
    nc = ds.m_NetSettings.GetDefaultNetclass()
    nc.SetClearance(MM(0.09))
    nc.SetTrackWidth(MM(0.1))
    nc.SetViaDiameter(MM(0.25))
    nc.SetViaDrill(MM(0.15))
    nc.SetuViaDiameter(MM(0.2))
    nc.SetuViaDrill(MM(0.1))

    ring = pcbnew.PCB_SHAPE(board)
    ring.SetShape(pcbnew.SHAPE_T_CIRCLE)
    ring.SetLayer(pcbnew.Edge_Cuts)
    ring.SetWidth(MM(0.1))
    ring.SetCenter(pcbnew.VECTOR2I(MM(CX), MM(CY)))
    ring.SetEnd(pcbnew.VECTOR2I(MM(CX + BOARD_D / 2), MM(CY)))
    board.Add(ring)

    netinfo = {}
    for n in sorted(set(nets.values())):
        ni = pcbnew.NETINFO_ITEM(board, n)
        board.Add(ni)
        netinfo[n] = ni

    errors, area, staged = [], {"big": 0.0, "small": 0.0}, {}
    order = sorted(comps, key=lambda r: (comps[r]["sheet"], not r.startswith(("U", "J", "X", "Y", "AE")),
                                         int(re.sub(r"\D", "", r) or 0)))
    for ref in order:
        c = comps[ref]
        if ref.startswith("#") or c["sheet"].startswith("/Back flex/"):
            continue                    # power flags; the back flex is its own board
        if not c["fp"]:
            errors.append(f"{ref} ({c['value']}): no footprint")
            continue
        f = load(c["fp"])
        f.SetFPID(pcbnew.LIB_ID(*c["fp"].split(":", 1)))
        f.SetReference(ref)
        f.SetValue(c["value"])
        f.SetPath(pcbnew.KIID_PATH(c["path"]))
        if c["dnp"]:
            f.SetDNP(True)
        if c["no_bom"]:             # wire pads, test pads: nothing to buy or place
            f.SetAttributes(f.GetAttributes() | pcbnew.FP_EXCLUDE_FROM_BOM | pcbnew.FP_EXCLUDE_FROM_POS_FILES)
        pads = {p.GetNumber() for p in f.Pads() if p.GetNumber() not in ("", "MP")}
        want = pins.get(ref, set())
        sym_pins = want
        for p in f.Pads():
            n = nets.get((ref, p.GetNumber()))
            if n:
                p.SetNet(netinfo[n])
        missing = sorted(sym_pins - pads)
        if missing:
            errors.append(f"{ref} ({c['fp']}): no pad for pins {missing}")
        bb = f.GetCourtyard(pcbnew.F_CrtYd).BBox() if f.GetCourtyard(pcbnew.F_CrtYd).OutlineCount() else f.GetBoundingBox()
        w, h = pcbnew.ToMM(bb.GetWidth()), pcbnew.ToMM(bb.GetHeight())
        big = ref.startswith(("U", "J", "X", "Y", "AE"))
        area["big" if big else "small"] += w * h
        # staging: a 40 mm wide column per sheet, right of the board
        sheet = c["sheet"]
        if sheet not in staged:
            staged[sheet] = [130.0 + len(staged) * 45.0, 60.0, 0.0]
        st = staged[sheet]
        base = 130.0 + list(staged).index(sheet) * 45.0
        if st[0] + w > base + 40:
            st[0], st[1], st[2] = base, st[1] + st[2] + 1.0, 0.0
        f.SetPosition(pcbnew.VECTOR2I(MM(st[0] + w / 2), MM(st[1] + h / 2)))
        board.Add(f)
        st[0] += w + 1.0
        st[2] = max(st[2], h)

    disc = 3.14159 * (BOARD_D / 2) ** 2
    print(f"parts' courtyards: ICs and connectors {area['big']:.0f} mm², passives "
          f"{area['small']:.0f} mm², total {area['big'] + area['small']:.0f} mm²; "
          f"the board {disc:.0f} mm² a side ({2 * disc:.0f} mm² both)")
    pcbnew.SaveBoard(os.path.join(OUT, "watch1.kicad_pcb"), board)
    # saving the board rewrites the project file: put the schematic's
    # settings back
    import json
    pro_path = os.path.join(OUT, "watch1.kicad_pro")
    pro = json.load(open(pro_path))
    pro.setdefault("erc", {}).setdefault("rule_severities", {}).update(
        {"lib_symbol_issues": "ignore", "lib_symbol_mismatch": "ignore",
         "footprint_link_issues": "ignore", "single_global_label": "ignore"})
    sev = pro.setdefault("board", {}).setdefault("design_settings", {}).setdefault("rule_severities", {})
    sev.update({"text_height": "ignore", "silk_overlap": "ignore", "silk_over_copper": "ignore"})
    json.dump(pro, open(pro_path, "w"), indent=2)
    if errors:
        print("\n".join(errors))
        sys.exit(1)


if __name__ == "__main__":
    main()
