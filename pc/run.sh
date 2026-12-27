#!/bin/bash
# run.sh NAME SCRIPT [columns]: runs the test program (pid name space of its own: the 32 bit C library refuses process numbers above 65535), pictures in build/run/NAME.png
cd "$(dirname "$(readlink -f "$0")")/.."; D=build/run/$1; mkdir -p $D; rm -f $D/*.ppm
timeout ${TMO:-55} unshare -Urpf --mount-proc ${BIN:-build/sss} build/disc $2 $D > $D/stdout 2>&1; echo "$1: exit $?"; grep -vE '^libc|^32-bit' $D/stdout | head -${HD:-40} | cut -c1-200; echo ...; tail -${T:-6} $D/stdout | cut -c1-300
if grep -q ^STACK $D/stdout; then $(ls -d ~/Android/Sdk/ndk/*/toolchains/llvm/prebuilt/linux-x86_64/bin | tail -1)/llvm-addr2line -f -s -e ${BIN:-build/sss} $(grep ^STACK $D/stdout | head -1 | cut -c6-) | paste - - | head -20; fi
P=$(ls $D/s*.ppm 2>/dev/null); [ -n "$P" ] && python3 pc/sheet.py build/run/$1.png ${3:-6} $P
