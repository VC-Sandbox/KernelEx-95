#!/usr/bin/env python3
"""resfix.py in.res out.res - clang port: make llvm-rc's compiled resources match rc.exe (VC6) in two points:
 1. DIALOG (classic, non-EX) controls whose class is one of the predefined names BUTTON, EDIT, STATIC, LISTBOX,
    SCROLLBAR, COMBOBOX (any case) get the class atom (FFFF, 0080..0085), as rc.exe stores them; llvm-rc writes
    the name as a string
 2. VERSIONINFO string values that are only "\0" get length 0 (rc.exe writes no value bytes); every wLength is
    recomputed
Everything else is copied unchanged. Used between `windres -O res` and `windres -J res -O coff`.

This file is part of KernelEx source code, licensed under the GNU General Public License version 2."""
import struct, sys
ATOMS = {'BUTTON':0x80,'EDIT':0x81,'STATIC':0x82,'LISTBOX':0x83,'SCROLLBAR':0x84,'COMBOBOX':0x85}
def rd_sz(d,o):
    if struct.unpack_from('<H',d,o)[0]==0xffff: return d[o:o+4],o+4
    e=o
    while d[e:e+2]!=b'\0\0': e+=2
    return d[o:e+2],e+2
def al(b): return b+b'\0'*((-len(b))%4)
def fix_dialog(d):
    style=struct.unpack_from('<I',d,0)[0]
    if d[2:4]==b'\xff\xff': return d  # DIALOGEX: leave
    n=struct.unpack_from('<H',d,8)[0]; o=18
    for _ in range(3): _,o=rd_sz(d,o)
    if style&0x40: _,o=rd_sz(d,o+2)
    out=bytearray(d[:o])
    for _ in range(n):
        while len(out)%4: out+=b'\0'
        o=(o+3)&~3
        hdr=d[o:o+18]; o+=18
        cls,o=rd_sz(d,o); txt,o=rd_sz(d,o); ed=struct.unpack_from('<H',d,o)[0]; extra=d[o:o+2+ed]; o+=2+ed
        if cls[:2]!=b'\xff\xff':
            name=cls[:-2].decode('utf-16le').upper()
            if name in ATOMS: cls=struct.pack('<HH',0xffff,ATOMS[name])
        out+=hdr+cls+txt+extra
    return bytes(out)
def fix_ver(d,o=0):
    L,VL,T=struct.unpack_from('<HHH',d,o)
    key,k=rd_sz(d,o+6); v=(k+3)&~3
    vb=VL*2 if T==1 else VL; val=d[v:v+vb]; c=(v+vb+3)&~3
    kids=[]
    while c<o+L:
        kl=struct.unpack_from('<H',d,c)[0]; kids.append(fix_ver(d,c)); c=(c+kl+3)&~3
    if T==1 and val==b'\0\0' and not kids: val=b''; VL=0
    body=al(struct.pack('<HHH',0,VL,T)+key)+val
    for i,kd in enumerate(kids): body=al(body)+kd
    return struct.pack('<H',len(body))+body[2:]
d=open(sys.argv[1],'rb').read(); o=0; out=b''
while o<len(d):
    ds,hs=struct.unpack_from('<II',d,o); hdr=d[o:o+hs]; data=d[o+hs:o+hs+ds]
    t=hdr[8:12]
    if t==b'\xff\xff\x05\x00': data=fix_dialog(data)
    elif t==b'\xff\xff\x10\x00': data=fix_ver(data)
    out+=al(struct.pack('<I',len(data))+hdr[4:]+data); o=(o+hs+ds+3)&~3
open(sys.argv[2],'wb').write(out)
