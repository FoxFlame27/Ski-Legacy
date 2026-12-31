#!/bin/bash
# paint.sh <car...>: gives a car's model a real paint material (Dec 31, the user: "the car colors dont work by the taycan").
#   CARS_WORK=<folder> with orig/<car>.glb (the model as it came) and plain/<car>.glb (the same without meshopt: plain.mjs);
#   the result: $CARS_WORK/new/<car>.glb. Needs python3 with numpy, numba, Pillow, trimesh + embreex, and the repo's node_modules.
#   1. wind_faces.mjs         triangles that look inwards turned round (holes in the bonnet, half wheels)
#   2. vis.py, labels.py      which triangles are seen from outside / from the seats -> which of them are paint, trim, glass
#   3. paint_materials.mjs    those split off into materials of their own (CarPaint)
#   4. shade.py, shade_normals.mjs   how open to the sky each corner is, baked into the model (soft shade in gaps and under the car)
set -e
T=$(cd "$(dirname "$0")" && pwd); W=${CARS_WORK:?}; mkdir -p "$W/new" "$W/paint"
for c in "$@"; do
  node "$T/../wind_faces.mjs" "$W/orig/$c.glb" "$W/new/${c}_w.glb"
  [ -f "$W/paint/$c.npz" ] || python3 "$T/vis.py" "$c" "(0.38,1.12,0.1)" "(-0.38,1.12,0.1)"
  python3 "$T/labels.py" "$c"
  node "$T/../paint_materials.mjs" "$W/new/${c}_w.glb" "$W/new/${c}_p.glb" "$W/paint/lab_$c.bin" "$W/paint/lab_$c.json"
  node "$T/plain.mjs" "$W/new/${c}_p.glb" "$W/new/${c}_plain.glb"
  python3 "$T/shade.py" "$W/new/${c}_plain.glb" "$c" "$W/paint/shade_$c.bin"
  node "$T/../shade_normals.mjs" "$W/new/${c}_p.glb" "$W/new/$c.glb" "$W/paint/shade_$c.bin"
  rm "$W/new/${c}_w.glb" "$W/new/${c}_p.glb"
done
# the Porsche's rims: python3 taycan_rim.py new/car_porsche_taycan.glb public/models/car_porsche_taycan.glb
