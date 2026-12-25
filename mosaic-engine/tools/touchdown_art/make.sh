#!/bin/sh
# Draws the celebration's pictures and packs them into engine/assets/touchdown.pack.
# Not part of the build: only for changing the art. Takes a good while on a plain processor.
#   PYTHON  a Python with bpy (Blender as a module, 5.x), numpy and Pillow
#   FONTS   a folder with SairaExtraCondensed.ttf and Anton.ttf (both from Google Fonts)
#   ART     a working folder for the pictures; node needs Playwright
set -e
here=$(cd "$(dirname "$0")" && pwd)
: "${PYTHON:=python3}" "${ART:?}" "${FONTS:?}"
export ART FONTS
mkdir -p "$ART/a" "$ART/g"
draw() { "$PYTHON" "$here/words_and_ball.py" "$@"; }
draw steel "$ART/a/steel" 1
WORD=GOAL draw steel "$ART/g/steel_GOAL" 1
for w in TOUCHDOWN GOAL; do
  WORD=$w PASS=face draw chrome "$ART/g/face_$w" 2 2,5
  WORD=$w PASS=edge draw chrome "$ART/g/edge_$w" 2 4
done
draw ball "$ART/a/ball24" .9
"$PYTHON" "$here/smoke.py" 512
node "$here/sparks.cjs"
"$PYTHON" "$here/pack.py" "$here/../../engine/assets/touchdown.pack"
