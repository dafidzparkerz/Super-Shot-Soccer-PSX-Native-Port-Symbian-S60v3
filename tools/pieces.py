#!/usr/bin/env python3
"""pieces.py <folder with BIN/> <out folder> : the two program parts the game loads later (562 films, 563 memory card), out of BIN/CDALL.BIN. CDINDEX.BIN: 16 bytes of head, then place and size of each piece"""
import struct,sys
d,out=sys.argv[1:3]; ix=open(d+'/BIN/CDINDEX.BIN','rb').read(); a=open(d+'/BIN/CDALL.BIN','rb')
for n in (562,563): at,size=struct.unpack_from('<II',ix,16+n*8); a.seek(at); open('%s/ov%d.bin'%(out,n),'wb').write(a.read(size))
