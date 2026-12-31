#!/bin/bash
# make.sh <racer_a … racer_h>: builds the racers of the ski races and packs them into public/models
# (needs a Python with bpy, numpy, scipy, numba and pillow: PY=<that python>)
cd "$(dirname "$0")" || exit 1
for n in "$@"; do "${PY:-python3}" make.py "$n" 2048 && "${PY:-python3}" pub.py "$n" "../../../public/models/$n.glb"; done
