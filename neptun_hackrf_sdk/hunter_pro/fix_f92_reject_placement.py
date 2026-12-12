#!/usr/bin/env python3
"""Repair the sole CI33 outside-section leak; do not modify placement gates."""
import hashlib,sys,struct
from pathlib import Path
def req(ok,msg):
    if not ok:raise ValueError(msg)
def sha(b):return hashlib.sha256(b).hexdigest()
def patch(root):
    before='cf62d2d0d525329a8437580bc69d81ac9ca178438826337948e014e6be26137b'
    after='89c8422b918d1d5bc5d1baeafd906bbb8af30aa6e2f817719fc864b4dbfbea54'
    for p in (root/'rx_plan.hpp',root/'hunter/candidate/rx_plan.hpp'):
        data=p.read_bytes();req(sha(data)==before,'unexpected input '+str(p))
        s=data.decode()
        a='  constexpr Range bands[]='
        req(s.count(a)==1,'table anchor')
        i=s.index(a);e=s.index(';',i)+1
        table=s[i:e].replace('  constexpr Range bands[]','static const Range preset_bands[]')
        s=s[:i]+s[e+1:]
        a='struct Window{';req(s.count(a)==1,'window anchor')
        s=s.replace(a,'#if defined(LPC43XX_M0)\n__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.reject_bands")))\n#endif\n'+table+'\n'+a,1)
        a='if(mask&bit)add(bands[i]);';req(s.count(a)==1,'lookup anchor')
        s=s.replace(a,'if(mask&bit){const volatile Range& r=preset_bands[i];add({r.lo,r.hi});}')
        req(sha(s.encode())==after,'unexpected output')
        p.write_bytes(s.encode())
    print('F92 placement fix: two exact source hashes PASS')
def verify(p):
    b=p.read_bytes();h=struct.unpack_from('<16sHHIIIIIHHHHHH',b)
    req(b[:7]==b'\x7fELF\x01\x01\x01' and h[1:4]==(1,40,1) and h[11]==40,'ARM REL')
    sh=[struct.unpack_from('<10I',b,h[6]+i*40) for i in range(h[12])]
    st=sh[h[13]];names=b[st[4]:st[4]+st[5]]
    name=lambda x:names[x[0]:].split(b'\0',1)[0].decode()
    entries=[x for x in sh if name(x)=='.rodata.ui.external_app.neptun_ui_lab.reject_bands']
    req(len(entries)==1,'single owned preset table')
    x=entries[0]
    expected=struct.pack('<20I',87500,108000,758000,788000,791000,821000,925000,960000,1805000,1880000,2110000,2170000,2620000,2690000,2400000,2483500,5150000,5350000,5470000,5850000)
    req(x[1]==1 and x[2]==2 and x[5]==80 and b[x[4]:x[4]+80]==expected,'table must be exact read-only bytes')
    req(not any(name(x)=='.rodata' and x[2]&2 and x[5] for x in sh),'generic rodata leak remains')
    print('F92 ARM REJECT TABLE PLACEMENT PASS')
if __name__=='__main__':
    req(not sys.flags.optimize,'Python optimization disabled')
    {'patch':patch,'verify':verify}[sys.argv[1]](Path(sys.argv[2]))
