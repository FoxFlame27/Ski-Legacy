#!/bin/bash
# make.sh [work dir]: the pictures of the Icecold Studio ident (public/intro/studio) from nothing but the scanned snow: about
# half an hour and 4 GB of memory. Needs python with bpy (Blender 5), numpy, scipy, shapely, numba, pillow. The shader that
# puts them together: Studio in native/src/game/intro.cpp (it has the same camera as geo.py)
set -e
D="$(cd "$(dirname "$0")" && pwd)"; mkdir -p "${1:-studio_work}"; cd "${1:-studio_work}"; P="${PYTHON:-python3}"
ONLY=sun $P "$D/shot.py" 1 2400 48 open 1.1; NOPOS=1 ONLY=sky $P "$D/shot.py" 1 1800 20 open 1.4
ONLY=sun $P "$D/shot.py" 0 1600 28 loose 1.5; ONLY=sky $P "$D/shot.py" 0 1000 12 loose 2.2
$P "$D/pack.py" open loose
