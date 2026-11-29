#!/usr/bin/env python3
"""P05 full firmware normalization and exact M4 reference payload check."""
from pathlib import Path
import datetime, hashlib, json, struct, sys
R=Path('reference/mayhem/build/firmware')
C=Path('mayhem/build/firmware')
O=Path('evidence')
def sha(b): return hashlib.sha256(b).hexdigest()
def checksum(b): return sum(x[0] for x in struct.iter_unpack('<I',b))&0xffffffff
def require(ok,msg):
    if not ok: raise ValueError(msg)
def normalize(b):
    require(len(b)==4194304 and checksum(b)==0,'Invalid firmware length/checksum')
    n=bytearray(b)
    for o,z,fmt in [(0xbdb83,11,'%b %d %Y'),(0xbdbaa,8,'%H:%M:%S')]:
        require(b[o+z]==0,'Missing build stamp terminator')
        datetime.datetime.strptime(b[o:o+z].decode('ascii'),fmt)
        n[o:o+z]=bytes(z)
    n[-4:]=bytes(4)
    return bytes(n)
def split(b):
    require(len(b)>84 and len(b)%4==0 and checksum(b)==0,'Invalid reference app checksum')
    tag=b[76:80]; off=struct.unpack_from('<I',b,80)[0]
    require((tag==bytes(4) and off==0) or (tag!=bytes(4) and 84<=off<len(b)-4 and off%4==0),'Invalid M4 offset')
    return tag,b[off:-4] if off else b''
def main():
    a=(R/'portapack-mayhem-firmware.bin').read_bytes()
    b=(C/'portapack-mayhem-firmware.bin').read_bytes()
    match=normalize(a)==normalize(b)
    report={'firmware':{'pass':match,'reference_sha256':sha(a),'candidate_sha256':sha(b),'different_bytes':sum(x!=y for x,y in zip(a,b))},'reference_m4':{}}
    for n in ('calculator','font_viewer','mcu_temperature','stopwatch','spec_an'):
        tag_a,ma=split((R/'application'/f'{n}.ppma').read_bytes())
        tag_b,mb=split((C/'application'/f'{n}.ppma').read_bytes())
        report['reference_m4'][n]={'pass':tag_a==tag_b and ma==mb,'tag':tag_a.hex(),'size':len(ma),'sha256':sha(ma)}
    report['pass']=match and all(v['pass'] for v in report['reference_m4'].values())
    (O/(sys.argv[1] if len(sys.argv)==2 else 'P05_firmware_qa.json')).write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))
    return 0 if report['pass'] else 1
if __name__=='__main__':sys.exit(main())
