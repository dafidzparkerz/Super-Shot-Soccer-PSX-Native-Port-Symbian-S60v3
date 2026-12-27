#!/bin/bash
# prepare.sh <folder with the .bin tracks>: takes what the build needs out of your own disc (Super Shot Soccer, USA, SLUS-01464, one .bin of 2352 byte sectors for each of the 7 tracks) and translates the program into C.
# Everything goes to build/, which is never committed.
set -e; S=$(readlink -f "$1"); cd "$(dirname "$(readlink -f "$0")")/.."; [ -d "$S" ] || { echo "usage: tools/prepare.sh <folder with the .bin tracks>"; exit 1; }
mkdir -p build/disc build/game build/gen
for i in 1 2 3 4 5 6 7; do f=$(ls "$S"/*[Tt]rack*$i*.bin 2>/dev/null | head -1); [ -n "$f" ] && ln -sfn "$f" build/disc/track$i.bin; done; [ -e build/disc/track1.bin ] || { echo "no track 1 (a name such as 'Super Shot Soccer (Track 1).bin')"; exit 1; }
python3 -I tools/isox.py build/disc/track1.bin build/game > build/disc.txt; [ -f build/game/SLUS_014.64 ] || { echo "this is not the disc SLUS-01464"; exit 1; }
python3 -I tools/pieces.py build/game build/game
python3 -I tools/rec.py build/game tools/funcs.txt src build/gen > build/rec.log; echo "$(grep -c functions build/rec.log) programs translated into build/gen"
