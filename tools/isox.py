import sys,struct,os
src,out=sys.argv[1:3]
f=open(src,'rb')
def sec(n):
    f.seek(n*2352); return f.read(2352)
def rd(lba,size):
    b=bytearray()
    while len(b)<size: b+=sec(lba)[24:24+2048]; lba+=1
    return bytes(b[:size])
def walk(lba,size,path):
    d=rd(lba,size); p=0
    while p<len(d):
        l=d[p]
        if l==0: p=(p//2048+1)*2048; continue
        e,=struct.unpack_from('<I',d,p+2); s,=struct.unpack_from('<I',d,p+10)
        fl=d[p+25]; nl=d[p+32]; n=d[p+33:p+33+nl]
        p+=l
        if n in(b'\0',b'\1'): continue
        name=n.decode('ascii','replace').split(';')[0]
        if '/' in name or name in('.','..'): raise SystemExit('bad name')
        q=path+'/'+name
        if fl&2: walk(e,s,q); continue
        if e*2352>=os.path.getsize(src): print(f'{e:7d} {s:10d} AUDIO {q}'); continue
        sub=sec(e)[18]
        print(f'{e:7d} {s:10d} sub={sub:02x} {q}')
        o=out+q; os.makedirs(os.path.dirname(o),exist_ok=True)
        open(o,'wb').write(rd(e,s))
v=sec(16)[24:]
print(v[:80])
walk(struct.unpack_from('<I',v,158)[0],struct.unpack_from('<I',v,166)[0],'')
