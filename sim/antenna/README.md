# Antenna simulation (openEMS)

`watch_rf.py` models the Watch 1 2.4 GHz antenna in three configurations:
`free` (no case), `case` (inside the 43 mm steel case) and `wrist` (in the case
on a muscle-tissue block). See the docstring for the geometry.

```
~/tools/openems-env/bin/python sim/antenna/watch_rf.py case
```

## Installing openEMS without sudo

openEMS is not packaged for Ubuntu 24.04 or conda-forge, so it is built from
source (release v0.0.36) against conda-forge libraries. These pins are needed:

| Pin | Why |
|---|---|
| `libboost-devel=1.86` | Boost 1.90 dropped the `boost_system` CMake package CSXCAD asks for |
| `vtk-io-ffmpeg`, `tbb-devel` | VTK's CMake targets reference them |
| `cython<3` | openEMS 0.0.36's `_nf2ff.pxd` does not compile with Cython 3 |
| `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` | CMake 4 rejects the old `cmake_minimum_required` |

```
micromamba create -p ~/tools/openems-env -c conda-forge python=3.11 cmake make \
  cxx-compiler c-compiler hdf5 vtk-base vtk-io-ffmpeg tbb-devel "libboost-devel=1.86" \
  cgal-cpp tinyxml numpy h5py matplotlib "cython<3" setuptools pip git
sim/antenna/build_openems.sh ~/tools/openems-env ~/tools/openems-src
```
