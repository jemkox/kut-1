#!/bin/bash
# Sequential ray-traced renders; run in the background:  nohup nice -n 10 bash render_all.sh &
cd "$(dirname "$0")"; mkdir -p out/turntable
R=1200; S=96
for v in hero front side back strap pcb pcb_back exploded; do
  [ -f out/$v.png ] || { blender -b -P render_watch.py -- out/$v.png $v $R $S bronze > out/$v.log 2>&1; python3 denoise.py out/$v.png; }
done
if [ ! -f out/turntable/done ]; then
  blender -b -P render_watch.py -- out/turntable turntable:36 720 48 bronze > out/turntable.log 2>&1
  python3 denoise.py out/turntable/f_*.png
  ffmpeg -y -framerate 12 -i out/turntable/f_%04d.png -c:v libx264 -pix_fmt yuv420p out/kut1_turntable.mp4 > /dev/null 2>&1 && touch out/turntable/done
fi
echo ALL DONE > out/done.txt
