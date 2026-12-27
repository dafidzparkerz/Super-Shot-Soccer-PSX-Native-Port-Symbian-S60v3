# the sections of a linked program begin at multiples of 32, as its variables are laid out for
import sys,struct
f=sys.argv[1];d=bytearray(open(f,'rb').read());so,=struct.unpack_from('<I',d,32);n,sx=struct.unpack_from('<HH',d,48);st,=struct.unpack_from('<I',d,so+40*sx+16)
for i in range(n):
    a,=struct.unpack_from('<I',d,so+40*i)
    if d[st+a:d.index(0,st+a)] in(b'.data',b'.bss'):struct.pack_into('<I',d,so+40*i+32,32)
open(f,'wb').write(d)
