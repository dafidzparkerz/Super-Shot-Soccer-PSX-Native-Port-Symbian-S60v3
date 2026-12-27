#!/usr/bin/env python3
"""art.py: icon and launcher pictures from the game's own title sequence, taken with the PC test program from the user's disc (bash pc/run.sh art pc/art.txt).
The results in symbian/data are the game's art: only for the user's own package, never to be published with the code."""
import os, struct
from PIL import Image, ImageDraw
R=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..'); D=R+'/symbian/data/'; shot=lambda n:Image.open(R+'/build/run/art/s%05d.ppm'%n).convert('RGB')
def save565(im,name):
    w,h=im.size; p=[[float(v) for v in c] for c in im.getdata()]; out=bytearray()
    for y in range(h):
        for x in range(w):
            c=p[y*w+x]; q=[]
            for k,n in enumerate((31,63,31)):
                v=max(0,min(255,c[k])); i=int(v*n/255+.5); q.append(i); e=v-i*255/n
                for dx,dy,f in ((1,0,7/16),(-1,1,3/16),(0,1,5/16),(1,1,1/16)):
                    if 0<=x+dx<w and y+dy<h: p[(y+dy)*w+x+dx][k]+=e*f
            out+=struct.pack('<H',q[0]<<11|q[1]<<5|q[2])
    open(D+name,'wb').write(out)
def shade(im,f):
    im=im.copy(); p=im.load(); w,h=im.size
    for y in range(h):
        for x in range(w): k=f(x/w,y/h); p[x,y]=tuple(int(v*k) for v in p[x,y])
    return im
BG=(10,5,34)
t=shot(290); u=t.crop((0,0,320,206)).resize((230,148),Image.LANCZOS); a=Image.new('RGB',(320,240),BG); a.paste(u,(-35,46)); p=a.load()
for y in range(240):
    for x in range(320):
        k=min(1,max(0,min((y-46)/26,(194-y)/26)))*min(1,max(0,(176-x)/34)); p[x,y]=tuple(int(c*k+b*(1-k)) for c,b in zip(p[x,y],BG))
b=shade(t,lambda x,y:.25); save565(a,'ui0.bin'); save565(b,'ui1.bin'); a.save(R+'/build/ui0.png'); b.save(R+'/build/ui1.png')
n=68; S=4; ic=t.crop((48,24,260,205)).resize((n,n),Image.LANCZOS)
m=Image.new('L',(n*S,n*S)); ImageDraw.Draw(m).rounded_rectangle((S,S,(n-1)*S-1,(n-1)*S-1),11*S,fill=255); m=m.resize((n,n),Image.LANCZOS)
ic.save(D+'icon.bmp'); m.save(D+'icon_mask.bmp'); ic.resize((240,240),Image.NEAREST).save(R+'/build/icon.png')
