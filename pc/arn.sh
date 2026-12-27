#!/bin/bash
# arn.sh NAME SCRIPT BLANK PICTURES: the ARM11 code in the emulator with a time estimate for so many pictures from that blank on (env W, H: size of the 3D picture)
cd "$(dirname "$(readlink -f "$0")")/.."; O=build/run/$1; mkdir -p $O; rm -f $O/*.ppm
python3 -I - $2 > $O/script <<'P'
import sys
K={n:1<<i for i,n in enumerate('SELECT L3 R3 START UP RIGHT DOWN LEFT L2 R2 L1 R1 TRI CIR X SQR STATE MAC1 MAC2 MAC3'.split())};ev=[]
for l in open(sys.argv[1]):
    w=l.split();t=int(w[0])
    if w[1]=='shot':ev.append((t,1,'shot s%05d'%t))
    elif w[1]=='shots':ev+=[(t+k*int(w[2]),1,'shot s%05d'%(t+k*int(w[2]))) for k in range(int(w[3]))]
    elif w[1]=='end':ev.append((t,2,'end'))
    else:b=sum(K[k] for k in w[1].split('+'));ev+=[(t,0,'%x'%b),(t+(int(w[2]) if len(w)>2 else 4),0,'0')]
end=min(e[0] for e in ev if e[1]==2)
for e in sorted(ev,key=lambda e:e[:2]):
    if e[0]<=end:print(e[0],e[2])
P
FROMVB=$3 NPIC=$4 timeout ${LIM:-110} ${RUN:-build/arun} ${ELF:-build/arm.elf} ${DISC:-build/disc} $O/script $O > $O/stdout 2>&1; echo "== $1: status $?"; grep -A${TOP:-24} 'pictures:\|STOP' $O/stdout || tail -5 $O/stdout
