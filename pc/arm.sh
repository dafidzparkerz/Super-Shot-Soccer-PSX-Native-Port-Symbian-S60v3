#!/bin/bash
# the phone's code (ARM11) for the emulator: build/arm.elf, build/arun
cd "$(dirname "$(readlink -f "$0")")/.."; export N=$(ls -d ~/Android/Sdk/ndk/28*/toolchains/llvm/prebuilt/linux-x86_64/bin | tail -1); export AO=build/arm$V; mkdir -p $AO; . ~/symbian/env.sh
DEF=${DEF--DMASKALL}; export F="--target=armv6-none-eabi -mcpu=arm1136jf-s -marm -mfloat-abi=soft -mno-unaligned-access -ffreestanding -fsigned-char -fno-strict-aliasing -fwrapv -fomit-frame-pointer -fno-vectorize -fno-slp-vectorize -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-addrsig -fno-ident -std=gnu99 -DPHONE -DPHONEMEM $DEF -w -O2 -Isrc -fno-builtin"
one() { o=$AO/$(basename $1 .c).o; [ -f $o ] && [ -z "$(find $1 src/*.h pc/arm.sh -newer $o 2>/dev/null)" ] && return; case $1 in src/gte.c) X="-nostdinc -Isrc/shim -ffunction-sections";; src/*|pc/*) X="-nostdinc -Isrc/shim";; *) X=-ffunction-sections;; esac; rm -f $o; $N/clang $F $X -c $1 -o $o.t && $N/llvm-objcopy -R .ARM.exidx -R .rel.ARM.exidx -R .ARM.attributes -R .note.GNU-stack -R .comment $o.t $o && python3 -I tools/armfix.py $o; rm -f $o.t; }; export -f one
ls build/gen/*.c src/*.c pc/stub.c | xargs -P $(nproc) -I{} bash -c 'one {}' 2>&1 | grep -E 'error|rror:' | head -20
for f in build/gen/*.c src/*.c pc/stub.c; do [ -f $AO/$(basename $f .c).o ] || { echo "error: $f was not compiled"; exit 1; }; done
python3 -I -c "import sys;print(open('src/all.ld').read().replace('@HOT@','\n'.join(' *(.text.%s)'%l.strip() for l in open('tools/hot.txt'))))" > build/all.ld      # the functions the phone's profile found busy lie together (tools/prof2.py)
rm -f $AO/id.o; echo "const unsigned g_buildId = 0x$(cat $(ls $AO/*.o | grep -v /stub.o) | md5sum | head -c 8);" > build/id.c; one build/id.c
arm-none-symbianelf-ld -r -T build/all.ld -o build/all$V.o $(ls $AO/*.o | grep -v /stub.o) 2>&1 | grep -v 'size of symbol'; python3 -I tools/secalign.py build/all$V.o
arm-none-symbianelf-ld -Ttext 0x10010000 -e t_main --no-undefined -o build/arm$V.elf build/all$V.o $AO/stub.o $(arm-none-symbianelf-gcc -print-libgcc-file-name) 2>&1 | grep -v 'size of symbol' | head -${LN:-20}; arm-none-symbianelf-size build/arm$V.elf
D=~/tools/recomp-venv/lib/python3.10/site-packages/unicorn; [ build/arun -nt pc/run.c ] || gcc -O2 -w -I$D/include pc/run.c -o build/arun $D/lib/libunicorn.so.2 -Wl,-rpath,$D/lib
