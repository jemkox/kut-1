#!/usr/bin/env bash
# build_openems.sh — build openEMS (fparser, CSXCAD, openEMS + Python bindings)
# from source into a conda environment, without sudo and without the Qt GUI.
# Prerequisite: a conda env with cmake, compilers, hdf5, vtk-base, boost, cgal,
# tinyxml, numpy, h5py, cython (see the README next to this script).
# Usage: build_openems.sh <conda env prefix> <source dir>
set -euo pipefail
ENV=$1
SRC=$2
TAG=v0.0.36
export PATH="$ENV/bin:$PATH"
export CMAKE_PREFIX_PATH="$ENV"
mkdir -p "$SRC"
cd "$SRC"
if [ ! -d openEMS-Project ]; then
  git clone --branch "$TAG" --recursive https://github.com/thliebig/openEMS-Project.git
fi
cd openEMS-Project
for part in fparser CSXCAD openEMS; do
  echo "== building $part"
  extra=""
  [ "$part" = "CSXCAD" ] && extra="-DFPARSER_ROOT_DIR=$ENV"
  [ "$part" = "openEMS" ] && extra="-DFPARSER_ROOT_DIR=$ENV -DCSXCAD_ROOT_DIR=$ENV -DWITH_MPI=0"
  cmake -S "$part" -B "build/$part" -DCMAKE_INSTALL_PREFIX="$ENV" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_PREFIX_PATH="$ENV" -DCMAKE_POLICY_VERSION_MINIMUM=3.5 $extra
  cmake --build "build/$part" -j 8
  cmake --install "build/$part"
done
echo "== python bindings"
export CSXCAD_INSTALL_PATH="$ENV" OPENEMS_INSTALL_PATH="$ENV"
python -m pip install --no-build-isolation ./CSXCAD/python
python -m pip install --no-build-isolation ./openEMS/python
python -c "import CSXCAD, openEMS; print('openEMS python OK')"
