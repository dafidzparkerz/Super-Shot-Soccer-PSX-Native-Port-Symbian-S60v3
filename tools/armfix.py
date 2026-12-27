# makes a clang ELF object readable for the old Symbian linker
import sys,struct
for f in sys.argv[1:]:
    d=bytearray(open(f,'rb').read()); struct.pack_into('<I',d,36,0x04000000)
    so,=struct.unpack_from('<I',d,32); n,=struct.unpack_from('<H',d,48)
    for i in range(n):
        s=list(struct.unpack_from('<10I',d,so+40*i))
        if s[1]==0x70000001 or s[1]==0x70000003:s[1]=1;s[2]=0;struct.pack_into('<10I',d,so+40*i,*s)
        if s[1]==9:
            s[2]&=~0x40; struct.pack_into('<10I',d,so+40*i,*s)
            for o in range(s[4],s[4]+s[5],8):
                a,r=struct.unpack_from('<2I',d,o); t=r&255
                if t in(28,29): struct.pack_into('<I',d,o+4,r&~255|1)
                elif t not in(2,42): raise SystemExit('%s: relocation %d'%(f,t))
    open(f,'wb').write(d)
