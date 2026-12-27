#!/usr/bin/env python3
"""prof2.py prof.bin all.sym [N]: the phone's profile with the names of static functions (all.sym: nm -n of the all.o that went into the program); FN=name: the hot places inside one function"""
import sys,struct,bisect,os
d=open(sys.argv[1],'rb').read();run,base,n,w=struct.unpack_from('<4I',d);c=struct.unpack_from('<8I',d,16);h=struct.unpack_from('<%dH'%(n*2),d,48)
S=[(int(l.split()[0],16),l.split()[2]) for l in open(sys.argv[2]) if not l.split()[2].startswith('$')];ad=[a for a,_ in S];g=next(a for a,s in S if s=='gt_run')
f={};p={}
for i in range(n):
    if h[i]:
        a=base+i*16-run+g+8;k=bisect.bisect(ad,a)-1;q=S[k][1] if 0<=k and a<ad[-1]+4096 else 'shell';f[q]=f.get(q,0)+h[i]
        if q==os.environ.get('FN'):p[a-8]=h[i]
t=c[0]-c[1]-c[2];print('looks %d, game %d, screen %d, sleep %d, system %d'%(c[0],t,c[1],c[2],c[3]))
for k,v in sorted(f.items(),key=lambda x:-x[1])[:int(sys.argv[3]) if len(sys.argv)>3 else 60]:print('%5.1f%% of game %6d %s'%(100*v/t,v,k))
for a,v in sorted(p.items()):print('%x %d'%(a,v))
