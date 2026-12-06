"""kicad.py — writes KiCad 9 schematics from a parts-and-nets description
(watch1 schematic generator, gen_watch1.py).

Every pin gets a global label with its net name (or a no-connect flag), so
the sheets read as a netlist drawn as symbols: KiCad's ERC and netlist see
the same connections the description gives, and nothing depends on wires
being drawn by hand.
"""
import os
import re
import uuid as _uuid

from sexp import lib_symbol, pins as lib_pins

GRID = 2.54
FONT = "(effects (font (size 1.27 1.27)))"
PROJECT = "watch1"
NS = _uuid.UUID("6b1d2f7e-55a1-4c8e-9f3b-0c1e2d3f4a5b")


def uid(*key):
    """stable uuids, so a rebuild changes only what changed"""
    return str(_uuid.uuid5(NS, "/".join(map(str, key))))


def q(s):
    return '"' + str(s).replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


def snap(v):
    return round(round(v / 1.27) * 1.27, 2)


# ---------------------------------------------------------------- symbols

TYPES = {"w": "power_in", "W": "power_out", "b": "bidirectional", "i": "input",
         "o": "output", "c": "open_collector", "x": "passive", "n": "no_connect", "t": "tri_state"}


class Sym:
    """a symbol: its library text and its pins per unit"""

    def __init__(self, lib_id, text, pins, units=1, ref="U"):
        self.lib_id, self.text, self.units, self.ref = lib_id, text, units, ref
        self.pins = pins            # [(unit, number, name, type, x, y, angle, hidden)]

    def name(self):
        return self.lib_id.split(":", 1)[1]


def from_kicad(lib, name, ref="U"):
    text = lib_symbol(lib, name)
    p = lib_pins(text, name)
    units = max([u for u, *_ in p] + [1])
    text = text.replace(f'(symbol "{name}"', f'(symbol "{lib}:{name}"', 1)
    return Sym(f"{lib}:{name}", text, p, units, ref)


def box(name, units, ref="U", value=None, footprint="", datasheet="", notes=""):
    """a rectangular symbol; units = [(left pins, right pins)], each pin
    (number, name, type letter); a name of '' is a gap"""
    pins, bodies = [], []
    for u, (left, right) in enumerate(units, 1):
        longest = max([len(p[1]) for p in left + right if p] + [4])
        w = snap(max(15.24, (longest * 1.27 * 0.75 + 2) * (2 if left and right else 1.2)))
        w = round(GRID * round(w / GRID), 2)
        rows = max(len(left), len(right))
        h = rows * GRID + GRID
        top = round(GRID * round((h / 2) / GRID), 2)
        x0, x1 = -w / 2, w / 2
        if not left:
            x0 = -GRID * 2
        if not right:
            x1 = GRID * 2
        x0, x1 = round(GRID * round(x0 / GRID), 2), round(GRID * round(x1 / GRID), 2)
        bodies.append((u, x0, top, x1, top - h))
        for side, lst in ((0, left), (1, right)):
            for i, p in enumerate(lst):
                if not p:
                    continue
                num, nm, t = p
                y = round(top - GRID * (i + 1), 2)
                x = x0 - GRID if side == 0 else x1 + GRID
                pins.append((u, num, nm, TYPES[t], x, y, 0.0 if side == 0 else 180.0, False))
    out = [f'(symbol {q("watch1:" + name)}',
           "(pin_names (offset 1.016))", "(exclude_from_sim no)", "(in_bom yes)", "(on_board yes)",
           f'(property "Reference" {q(ref)} (at 0 {bodies[0][2] + 2.54} 0) {FONT})',
           f'(property "Value" {q(value or name)} (at 0 {bodies[0][4] - 2.54} 0) {FONT})',
           f'(property "Footprint" {q(footprint)} (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))',
           f'(property "Datasheet" {q(datasheet)} (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))',
           f'(property "Description" {q(notes)} (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))']
    for u, x0, y0, x1, y1 in bodies:
        out.append(f'(symbol {q(f"{name}_{u}_1")} (rectangle (start {x0} {y0}) (end {x1} {y1}) '
                   "(stroke (width 0.254) (type default)) (fill (type background)))")
        for (pu, num, nm, t, x, y, a, _h) in pins:
            if pu != u:
                continue
            out.append(f"(pin {t} line (at {x} {y} {int(a)}) (length 2.54) "
                       f"(name {q(nm)} {FONT}) (number {q(num)} {FONT}))")
        out.append(")")
    if len(units) > 1:
        out.insert(1, "(unit_names_hidden)" if False else "")
    out.append(")")
    return Sym("watch1:" + name, "\n".join(o for o in out if o), pins, len(units), ref)


# ---------------------------------------------------------------- sheets

class Sheet:
    def __init__(self, name, file, paper="A3", title="", on_board=True):
        self.name, self.file, self.paper, self.title = name, file, paper, title
        self.on_board = on_board    # False: its parts go on another board (the back flex)
        self.standalone_only = []   # parts only in write_standalone's copy
        self.parts = []             # (ref, sym, unit, x, y, nets, props)
        self.texts = []
        self.flags = []

    def place(self, ref, sym, x, y, nets, unit=1, value=None, footprint=None, dnp=False, off_board=False,
              notes=None, no_bom=False):
        # no_bom: on the board but nothing to buy or place (wire pads, the flex's tail)
        self.parts.append(dict(ref=ref, sym=sym, unit=unit, x=snap(x), y=snap(y), nets=nets,
                               value=value, footprint=footprint, dnp=dnp, notes=notes,
                               off_board=off_board, no_bom=no_bom, mpn=None, mfr=None))

    def text(self, x, y, s, size=1.27):
        self.texts.append((snap(x), snap(y), s, size))


class Design:
    def __init__(self, title):
        self.title = title
        self.sheets = []
        self.syms = {}

    def sheet(self, *a, **k):
        s = Sheet(*a, **k)
        self.sheets.append(s)
        return s

    # -------------------------------------------------------------- checks

    def check(self):
        """every pin of every placed unit named in its nets (or NC); a net
        with one pin is an error unless it is a test pad's"""
        errors, count = [], {}
        refs = {}
        for s in self.sheets:
            for p in s.parts:
                key = (p["ref"], p["unit"])
                if key in refs:
                    errors.append(f"{p['ref']} unit {p['unit']} placed twice")
                refs[key] = 1
                mine = [x for x in p["sym"].pins if x[0] in (0, p["unit"]) and x[3] != "no_connect"]
                nums = {x[1] for x in mine}
                for n in p["nets"]:
                    if n not in nums:
                        errors.append(f"{p['ref']}: no pin {n} in unit {p['unit']}")
                for x in mine:
                    if x[1] not in p["nets"] and not x[7]:
                        errors.append(f"{p['ref']}: pin {x[1]} ({x[2]}) not assigned")
                for n, net in p["nets"].items():
                    if net is not None:
                        count.setdefault(net, []).append(f"{p['ref']}.{n}")
        for net, ps in count.items():
            if len({x.split('.')[0] for x in ps}) < 2 and not net.startswith("TP_") \
                    and len(ps) < 2:
                errors.append(f"net {net} has one pin: {ps}")
        return errors, count

    # -------------------------------------------------------------- writing

    def write(self, outdir):
        root_uuid = uid("root")
        sheet_uuids = {s.file: uid("sheet", s.file) for s in self.sheets}
        for i, s in enumerate(self.sheets, 2):
            self._write_sheet(s, f"{outdir}/{s.file}", root_uuid, sheet_uuids[s.file], i)
        self._write_root(outdir, root_uuid, sheet_uuids)
        self._write_lib(outdir)
        self._write_project(outdir)

    def _write_lib(self, outdir):
        own = sorted({p["sym"].lib_id: p["sym"] for s in self.sheets for p in s.parts
                      if p["sym"].lib_id.startswith("watch1:")}.items())
        body = []
        for lib_id, sym in own:
            body.append(sym.text.replace(f'(symbol {q(lib_id)}', f'(symbol {q(sym.name())}', 1))
        open(f"{outdir}/watch1.kicad_sym", "w").write(
            '(kicad_symbol_lib (version 20241209) (generator "watch1_gen") (generator_version "1")\n'
            + "\n".join(body) + "\n)\n")
        libs = {p["sym"].lib_id.split(":")[0] for s in self.sheets for p in s.parts} - {"watch1"}
        fplibs = set()
        for s in self.sheets:
            for p in s.parts:
                fp = p["footprint"]
                if fp is None:
                    m = re.search(r'\(property "Footprint" "([^"]*)"', p["sym"].text)
                    fp = m.group(1) if m else ""
                if ":" in fp:
                    fplibs.add(fp.split(":")[0])
        fplibs.discard("watch1")
        open(f"{outdir}/fp-lib-table", "w").write(
            '(fp_lib_table\n  (version 7)\n  (lib (name "watch1")(type "KiCad")'
            '(uri "${KIPRJMOD}/watch1.pretty")(options "")(descr "Watch 1 footprints"))\n'
            + "".join(f'  (lib (name "{lib}")(type "KiCad")(uri "${{KICAD9_FOOTPRINT_DIR}}/{lib}.pretty")'
                      '(options "")(descr ""))\n' for lib in sorted(fplibs)) + ")\n")
        open(f"{outdir}/sym-lib-table", "w").write(
            '(sym_lib_table\n  (version 7)\n  (lib (name "watch1")(type "KiCad")'
            '(uri "${KIPRJMOD}/watch1.kicad_sym")(options "")(descr "Watch 1 parts"))\n'
            + "".join(f'  (lib (name "{lib}")(type "KiCad")(uri "${{KICAD9_SYMBOL_DIR}}/{lib}.kicad_sym")'
                      '(options "")(descr ""))\n' for lib in sorted(libs)) + ")\n")

    def _write_project(self, outdir):
        import json
        pro = {"meta": {"filename": "watch1.kicad_pro", "version": 3},
               "schematic": {"legacy_lib_dir": "", "legacy_lib_list": []},
               "sheets": [[uid("root"), "Root"]] + [[uid("sheet", s.file), s.name] for s in self.sheets],
               "erc": {"rule_severities": {"lib_symbol_issues": "ignore",
                                           "lib_symbol_mismatch": "ignore",
                                           "footprint_link_issues": "ignore",
                                           "single_global_label": "ignore"}}}
        path = f"{outdir}/watch1.kicad_pro"
        if os.path.exists(path):            # keep what pcb.py and KiCad put there
            old = json.load(open(path))
            old.update({k: v for k, v in pro.items() if k != "erc"})
            old.setdefault("erc", {}).setdefault("rule_severities", {}).update(
                pro["erc"]["rule_severities"])
            pro = old
        open(path, "w").write(json.dumps(pro, indent=2) + "\n")

    def _head(self, file_uuid, paper, title, page):
        return [f'(kicad_sch (version 20250114) (generator "eeschema") (generator_version "9.0")',
                f'(uuid {q(file_uuid)})', f'(paper {q(paper)})',
                f'(title_block (title {q(title)}) (date "2026-12-05") (rev "0.1") '
                f'(company "Watch 1") (comment 1 "Generated by hw/watch1/gen/gen_watch1.py: edit that, not this file"))']

    def _write_root(self, outdir, root_uuid, sheet_uuids):
        out = self._head(root_uuid, "A4", self.title, 1)
        out.append("(lib_symbols)")
        x, y = 25.4, 30.48
        for i, s in enumerate(self.sheets):
            sx, sy = x + (i % 3) * 63.5, y + (i // 3) * 45.72
            out.append(
                f'(sheet (at {sx} {sy}) (size 50.8 30.48) (fields_autoplaced yes) '
                "(stroke (width 0.1524) (type solid)) (fill (color 0 0 0 0.0000)) "
                f'(uuid {q(sheet_uuids[s.file])}) '
                f'(property "Sheetname" {q(s.name)} (at {sx} {sy - 0.7} 0) (effects (font (size 1.27 1.27)) (justify left bottom))) '
                f'(property "Sheetfile" {q(s.file)} (at {sx} {sy + 31.1} 0) (effects (font (size 1.27 1.27)) (justify left top))) '
                f'(instances (project {q(PROJECT)} (path {q("/" + root_uuid)} (page {q(str(i + 2))})))))')
        out.append(f'(sheet_instances (path "/" (page "1")))')
        out.append("(embedded_fonts no))")
        open(f"{outdir}/watch1.kicad_sch", "w").write("\n".join(out) + "\n")

    def write_standalone(self, sheet, outdir, project, title):
        """one sheet as the root of its own project (the back flex), its parts
        on that project's board; libraries shared with the main project"""
        global PROJECT
        main, PROJECT = PROJECT, project
        os.makedirs(outdir, exist_ok=True)
        su = uid("standalone", project)
        was, sheet.on_board = sheet.on_board, True
        out = self._head(su, sheet.paper, title, 1)
        parts = sheet.parts + sheet.standalone_only
        libs = {p["sym"].lib_id: p["sym"].text for p in parts}
        out.append("(lib_symbols\n" + "\n".join(libs[k] for k in sorted(libs)) + "\n)")
        for p in parts:
            out += self._symbol(p, f"/{su}", project, True)
        for (x, y, t, size) in sheet.texts:
            out.append(f'(text {q(t)} (exclude_from_sim no) (at {x} {y} 0) '
                       f'(effects (font (size {size} {size})) (justify left top)) (uuid {q(uid("text", project, x, y))}))')
        out.append('(sheet_instances (path "/" (page "1")))')
        out.append("(embedded_fonts no))")
        open(f"{outdir}/{project}.kicad_sch", "w").write("\n".join(out) + "\n")
        sheet.on_board = was
        PROJECT = main
        import json
        path = f"{outdir}/{project}.kicad_pro"
        pro = json.load(open(path)) if os.path.exists(path) else {}
        pro.update({"meta": {"filename": f"{project}.kicad_pro", "version": 3}})
        pro.setdefault("erc", {}).setdefault("rule_severities", {}).update(
            {"lib_symbol_issues": "ignore", "lib_symbol_mismatch": "ignore",
             "footprint_link_issues": "ignore", "single_global_label": "ignore"})
        open(path, "w").write(json.dumps(pro, indent=2) + "\n")
        for name in ("sym-lib-table", "fp-lib-table"):
            t = open(os.path.join(outdir, "..", name)).read().replace("${KIPRJMOD}/", "${KIPRJMOD}/../")
            open(os.path.join(outdir, name), "w").write(t)

    def _write_sheet(self, s, path, root_uuid, su, page):
        out = self._head(su, s.paper, f"{self.title}: {s.title or s.name}", page)
        libs = {}
        for p in s.parts:
            libs[p["sym"].lib_id] = p["sym"].text
        out.append("(lib_symbols\n" + "\n".join(libs[k] for k in sorted(libs)) + "\n)")
        inst_path = f"/{root_uuid}/{su}"
        for p in s.parts:
            out += self._symbol(p, inst_path, s.file, s.on_board)
        for (x, y, t, size) in s.texts:
            out.append(f'(text {q(t)} (exclude_from_sim no) (at {x} {y} 0) '
                       f'(effects (font (size {size} {size})) (justify left top)) (uuid {q(uid("text", s.file, x, y))}))')
        out.append("(embedded_fonts no))")
        open(path, "w").write("\n".join(out) + "\n")

    def _symbol(self, p, inst_path, file, on_board=True):
        sym, ref, unit, X, Y = p["sym"], p["ref"], p["unit"], p["x"], p["y"]
        if p["value"]:
            value = p["value"]
        else:                       # the symbol's own Value: the orderable part number
            m = re.search(r'\(property "Value" "([^"]*)"', sym.text)
            value = m.group(1) if m else sym.name()
        fp = p["footprint"]
        if fp is None:
            m = re.search(r'\(property "Footprint" "([^"]*)"', sym.text)
            fp = m.group(1) if m else ""
        k = ("sym", file, ref, unit)
        out = [f'(symbol (lib_id {q(sym.lib_id)}) (at {X} {Y} 0) (unit {unit}) '
               f'(exclude_from_sim no) (in_bom {"no" if ref.startswith("TP") or p.get("off_board") or p.get("no_bom") or not on_board else "yes"}) (on_board {"yes" if on_board and not p.get("off_board") else "no"}) (dnp {"yes" if p["dnp"] else "no"}) '
               f'(uuid {q(uid(*k))})']
        body = [b for b in sym.pins if b[0] in (0, unit)]
        ys = [b[5] for b in body] or [0]
        xs = [b[4] for b in body] or [0]
        if len(body) == 2 and all(b[4] == 0 for b in body):
            # a standing two-pin part: its labels are above and below, so
            # the reference and value go beside it
            left = "(effects (font (size 1.27 1.27)) (justify left))"
            out.append(f'(property "Reference" {q(ref)} (at {snap(X + 2.54)} {snap(Y - 1.27)} 0) {left})')
            out.append(f'(property "Value" {q(value)} (at {snap(X + 2.54)} {snap(Y + 1.27)} 0) {left})')
        else:
            out.append(f'(property "Reference" {q(ref)} (at {X} {snap(Y - max(ys) - 3.81)} 0) {FONT})')
            out.append(f'(property "Value" {q(value)} (at {X} {snap(Y - min(ys) + 3.81)} 0) {FONT})')
        out.append(f'(property "Footprint" {q(fp)} (at {X} {Y} 0) (effects (font (size 1.27 1.27)) (hide yes)))')
        out.append(f'(property "Datasheet" "" (at {X} {Y} 0) (effects (font (size 1.27 1.27)) (hide yes)))')
        for name in ("MPN", "Manufacturer"):
            v = p.get("mpn" if name == "MPN" else "mfr")
            if v:
                out.append(f'(property "{name}" {q(v)} (at {X} {Y} 0) (effects (font (size 1.27 1.27)) (hide yes)))')
        if p["notes"]:
            out.append(f'(property "Notes" {q(p["notes"])} (at {X} {Y} 0) (effects (font (size 1.27 1.27)) (hide yes)))')
        for b in sym.pins:
            if b[0] in (0, unit):
                out.append(f'(pin {q(b[1])} (uuid {q(uid(*k, "pin", b[1]))}))')
        out.append(f'(instances (project {q(PROJECT)} (path {q(inst_path)} (reference {q(ref)}) (unit {unit}))))')
        out.append(")")
        # labels and no-connects at each pin's end
        done = set()
        for (_u, num, _nm, t, px, py, a, hidden) in body:
            ex, ey = snap(X + px), snap(Y - py)
            if (ex, ey) in done or t == "no_connect":
                continue
            net = p["nets"].get(num, "<missing>")
            if hidden and num not in p["nets"]:
                continue
            done.add((ex, ey))
            if net is None:
                out.append(f'(no_connect (at {ex} {ey}) (uuid {q(uid(*k, "nc", num))}))')
                continue
            # the label points away from the body: the pin's own angle is
            # the direction from its end into the body
            la = {0: 180, 180: 0, 90: 270, 270: 90}[int(a)]
            just = {180: "right", 0: "left", 90: "left", 270: "right"}[la]
            out.append(f'(global_label {q(net)} (shape passive) (at {ex} {ey} {la}) (fields_autoplaced yes) '
                       f'(effects (font (size 1.27 1.27)) (justify {just})) (uuid {q(uid(*k, "gl", num))}) '
                       f'(property "Intersheetrefs" "${{INTERSHEET_REFS}}" (at {ex} {ey} 0) '
                       '(effects (font (size 1.27 1.27)) (hide yes))))')
        return out
