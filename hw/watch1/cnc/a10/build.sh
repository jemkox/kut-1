#!/bin/bash
set -e
cd "$(dirname "$0")"
for f in a10 verify preview explode cradle;do ~/tools/cad/venv/bin/python -u "$f.py"; done
