#!/bin/sh
# Renders the screen on the host into .pio/preview/*.png.
set -e
cd "$(dirname "$0")/.."
out=.pio/preview
mkdir -p "$out"
ui=freeink-sdk/libs/ui/FreeInkUI
g++ -std=gnu++2a -O1 -Isrc -Iinclude/fonts -I$ui/include \
  test/preview.cpp src/Screen.cpp $ui/src/FreeInkUI.cpp -o "$out/preview"
"$out/preview" "$out"
python3 -c "
import glob
from PIL import Image
for p in sorted(glob.glob('$out/*.pbm')):
    Image.open(p).convert('L').save(p[:-4] + '.png')
    print(p[:-4] + '.png')
"
