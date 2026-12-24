P130 routing, 2026-12-23. Order: swaps.py (6 parts), pre.py (free tight power copper), route2.py export,
stageA.py + pfp.cpp (-DHCV=8 -DTWV=4: high-current nets at 0.20 mm), reserve.py, mkB.py,
pfx.cpp (-DHCV=8: signals, 0.20 mm hole to copper; 0.15 mm at round balls), route3.py import and finish.
left.py lists what is under 0.20 mm from a DRC made with --all-track-errors (without it KiCad stops near 200).
