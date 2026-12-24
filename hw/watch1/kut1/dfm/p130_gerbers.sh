#!/bin/bash
# p129_gerbers.sh BOARD OUT.zip — the JLCPCB Gerber zip for P130: Protel-named Gerbers
# (8 copper layers, masks, pastes, silkscreens, outline) and Excellon drills (PTH / NPTH).
set -e
board=${1:-$(dirname "$0")/P130/watch1.kicad_pcb}; out=${2:-$(dirname "$0")/P130/KUT1_P130_JLCPCB.zip}
t=$(mktemp -d)
kicad-cli pcb export gerbers --layers F.Cu,In1.Cu,In2.Cu,In3.Cu,In4.Cu,In5.Cu,In6.Cu,B.Cu,F.Mask,B.Mask,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,Edge.Cuts \
  -o "$t/" "$board" >/dev/null
kicad-cli pcb export drill --format excellon --excellon-separate-th --excellon-units mm --drill-origin absolute -o "$t/" "$board" >/dev/null
rm -f "$t"/*.gbrjob
python3 -c "import sys,zipfile,os; z=zipfile.ZipFile(sys.argv[1],'w',zipfile.ZIP_DEFLATED); [z.write(os.path.join(sys.argv[2],f),f) for f in sorted(os.listdir(sys.argv[2]))]; z.close()" "$out" "$t"
rm -rf "$t"; echo "$out"
