#!/usr/bin/env bash
# The finished Windows game, really started (.github/workflows/native.yml), with software graphics: 1. it crashes on
# purpose three times, and each time has to leave its crash.txt; 2. from a folder with an ü in its name it loads
# everything, walks, skis and rides a lift by itself, and has to say PASS.
# usage: start_windows.sh <the folder with SkiLegacy.exe and assets>
set -u
SRC=$(cd "$1" && pwd)
OUT=$(dirname "$SRC")/start
RUN="$OUT/Spiele für mich"
rm -rf "$OUT"; mkdir -p "$RUN"
cp "$SRC/SkiLegacy.exe" "$RUN/"
cp /c/msys64/ucrt64/bin/opengl32.dll /c/msys64/ucrt64/bin/libgallium_wgl.dll "$RUN/"
cp -r "$SRC/assets" "$RUN/"
export PATH="$PATH:/c/msys64/ucrt64/bin" GALLIUM_DRIVER=llvmpipe SDL_AUDIODRIVER=dummy
SAVES="$APPDATA/SkiLegacy/SkiLegacy"
cd "$RUN"
bad=0
for how in read stack throw; do
  rm -f "$SAVES/crash.txt"
  SKI_LEGACY_TESTCRASH=$how timeout 60 ./SkiLegacy.exe --autotest > "$OUT/crash_$how.log.txt" 2>&1
  if [ -s "$SAVES/crash.txt" ]; then cp "$SAVES/crash.txt" "$OUT/crash_$how.txt"; echo "crash '$how': written down"; sed -n 2,8p "$OUT/crash_$how.txt"
  else echo "crash '$how': NOTHING was written down"; bad=1; fi
done
rm -f "$SAVES/crash.txt"
SKI_LEGACY_SPARSE=8 timeout 1380 ./SkiLegacy.exe --autotest --no-intro --no-menu --size 640x360 --quality switch --frames 900 --png "$(cygpath -w "$OUT/o.png")" > "$OUT/log.txt" 2>&1
code=$?
echo "the game ended with $code"
grep -a "gfx: \|\[autotest\] PASS\|\[autotest\] FAIL\|FAILED\|error" "$OUT/log.txt" | head -30
if [ -s "$SAVES/crash.txt" ]; then cp "$SAVES/crash.txt" "$OUT/crash.txt"; echo "IT CRASHED:"; cat "$OUT/crash.txt"; bad=1; fi
if ! grep -aq "\[autotest\] PASS" "$OUT/log.txt"; then echo "no PASS; the last lines:"; tail -25 "$OUT/log.txt"; bad=1; fi
exit $bad
