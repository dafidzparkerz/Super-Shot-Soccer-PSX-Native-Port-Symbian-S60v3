#!/bin/bash
# builds build/sss (static 32 bit Linux, NDK compiler)
cd "$(dirname "$(readlink -f "$0")")/.."; N=$(ls -d ~/Android/Sdk/ndk/*/toolchains/llvm/prebuilt/linux-x86_64/bin | tail -1); export N; mkdir -p build/gen build/pc build/disc
[ -f build/game/SLUS_014.64 ] || { echo "first: tools/prepare.sh <folder with the .bin tracks>"; exit 1; }
python3 -I tools/rec.py build/game tools/funcs.txt src build/gen > build/rec.log || { tail build/rec.log; exit 1; }
export W="-w -O1 -g -fno-pic -fno-omit-frame-pointer -fno-strict-aliasing -fwrapv -Wno-int-conversion -Wno-incompatible-function-pointer-types -Isrc"
one() { o=build/pc/$(basename $1 .c).o; [ -z "$(find $1 src/*.h pc/mk.sh -newer $o 2>/dev/null)" ] && [ -f $o ] && return; case $1 in src/*) X="-DPCTEST -ffreestanding -fno-builtin -nostdinc -Isrc/shim -fsigned-char";; build/*) X=-fno-builtin;; esac; $N/i686-linux-android21-clang $W $X -std=gnu99 -c $1 -o $o || rm -f $o; }; export -f one
ls build/gen/*.c src/rt.c src/gpu.c src/gte.c src/spu.c src/film.c src/state.c src/popup.c src/cdz.c src/cda.c pc/main.c | xargs -P $(nproc) -I{} bash -c 'one {}' 2>&1 | grep -E 'error' | head -30
S=$(for x in rt gpu gte spu film state popup cdz cda; do echo build/pc/$x.o; done); mkdir -p build/pc2; echo "const unsigned g_buildId = 0x$(cat $S build/pc/f?.o build/pc/f??.o build/pc/o*.o | md5sum | head -c 8);" > build/pc2/id.c; $N/i686-linux-android21-clang -c build/pc2/id.c -o build/pc2/id.o
ld -m elf_i386 -r -T src/state.ld -o build/pc2/core.o $S build/pc2/id.o; rm -f build/sss
$N/i686-linux-android21-clang -static -Wl,-Tdata=0x0c000000 build/pc2/core.o build/pc/main.o build/pc/f?.o build/pc/f??.o build/pc/o*.o -lm -o build/sss 2>&1 | grep -E 'error|>>>' | head -${LN:-40}; ls -la build/sss
