"""Synthetic NHJ3 for F2 only; no operator logs or identity."""
import struct,zlib,sys
from pathlib import Path
def build(path,n):
    frames=[]
    def add(kind,*words):
        assert len(words)<=9
        data=struct.pack('<11I',0x39484e00|kind,len(frames),*words,*([0]*(9-len(words))))
        frames.append(data+struct.pack('<I',zlib.crc32(data)))
    add(1,3,10000,7100000,100,500,12,24,20,256)
    add(4,20261231,235959,1,14,1,1,0)
    add(5,200000,300000,0,0,0,0)
    add(7,20261231,235959,20270101,0)
    epoch=0
    for i in range(n):
        if i in (10,64,128):
            epoch+=1;add(8,epoch,epoch,24,20,12+epoch)
        add(2,10000+i*100,1000+i*20,10,epoch,i+1,(-200)&0xffffffff,(-900)&0xffffffff,1024,500)
    add(3,n,4000,17 if n else 0,0,0,0)
    Path(path).write_bytes(b''.join(frames))
build(sys.argv[1],129)
build(sys.argv[2],0)
