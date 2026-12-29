#!/bin/bash
set -e
cd "$(dirname "$0")"
for f in a10 verify preview cradle;do OPENBLAS_CORETYPE=ARMV8 ~/.venvs/cq/bin/python -u "$f.py"; done
