#!/usr/bin/env python3
"""Check simple Mayhem .ppma additive checksum; binary is not a full hardware test."""
from pathlib import Path
import sys,struct,hashlib
p=Path(sys.argv[1]);b=p.read_bytes()
assert len(b)>128 and len(b)%4==0, "Not 32-bit aligned PPMA"
stored=struct.unpack_from("<I",b,len(b)-4)[0]
actual=sum(struct.unpack_from("<"+"I"*((len(b)-4)//4),b)) & 0xffffffff
assert stored==actual,(hex(stored),hex(actual))
assert b"NEPTUN MB A02" in b[:160], "Missing A02 label"
assert b"PSAN" in b[:160], "Missing baseband image marker"
print("PPMA QA: len",len(b),"sha256",hashlib.sha256(b).hexdigest(),"sum",hex(stored))
