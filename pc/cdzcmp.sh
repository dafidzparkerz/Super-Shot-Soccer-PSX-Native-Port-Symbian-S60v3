#!/bin/bash
# cdzcmp.sh OLDPROGRAM SCRIPT...: every script with the old program and the .bin tracks, and with the new one and the .cdz, at the same time: pictures, memory and sound must be equal. Env (FILM=1 ...) goes to both
cd "$(dirname "$(readlink -f "$0")")/.."; OLDP=$1; shift; R=build/cmp; mkdir -p $R
one() { k=$1; s=$2; n=$(basename $s .txt)$TAG; D=$R/$n.$k; rm -rf $D; mkdir -p $D/disc $D/out; mkdir -p build/disc/card; cp -r build/disc/card $D/disc/; mkdir $D/disc/states
  if [ $k = old ]; then ln -s $PWD/build/disc/track?.bin $D/disc/; export DISCS=; unset DISCS; B=$OLDP; else ln -s ${CDZ:-$PWD/../dist/SuperShotSoccer.cdz} $D/disc/game.cdz; export DISCS=$D/disc/game.cdz; B=build/sss; fi
  SND=$D/snd timeout ${TMO:-110} unshare -Urpf --mount-proc $B $D/disc $s $D/out > $D/stdout 2>&1; echo $? > $D/status; (cd $D/out; md5sum *.ppm 2>/dev/null) > $D/pics; md5sum < $D/snd > $D/sndsum; }
export -f one; export R OLDP TAG
for s in "$@"; do echo "old $s"; echo "new $s"; done | xargs -P $(( $(nproc) - 1 )) -L1 bash -c 'one $0 $1'
for s in "$@"; do n=$R/$(basename $s .txt)$TAG; e=$(grep -h '^end at' $n.old/stdout); f=$(grep -h '^end at' $n.new/stdout); P=different; cmp -s $n.old/pics $n.new/pics && P=equal; S=different; cmp -s $n.old/sndsum $n.new/sndsum && S=equal; M=different; [ -n "$e" ] && [ "$e" = "$f" ] && M=equal
  echo "$(basename $n): status $(cat $n.old/status) $(cat $n.new/status), $(wc -l < $n.new/pics) pictures $P, sound $S ($(stat -c %s $n.new/snd)), end $M | $f | music $(grep -c 'music: track' $n.new/stdout), errors $(grep -ciE 'error|damaged$|failed|no function' $n.new/stdout)"; rm -f $n.*/snd.keep; [ $S = equal ] && rm -f $n.*/snd; done
