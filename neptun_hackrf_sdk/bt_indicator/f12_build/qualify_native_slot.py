#!/usr/bin/env python3
"""Static gate for a *linked* native slot. No address obtained from IPC data.
Use with the actual F12 M4 ELF before M0 compilation; then verify both final ELFs.
Does not establish bus accessibility, runtime ownership, or a production build.
"""
import argparse, json
from pathlib import Path
from audit_placement import Elf, extent, inside, overlap, require, sha

RAM=(0x10000000,0x10020000)
SIZE=272

def check_m4(path):
    elf=Elf(path)
    require(tuple(elf.sym(x)[1] for x in ('__ram_start__','__ram_end__'))==RAM,'M4 RAM')
    require(elf.value32('shared_memory')==0x10090000,'M4 shared reference')
    name,a,z,t,i=elf.sym('f12_native_slot')
    require(t==1 and z==SIZE and a%8==0,'slot type/size/alignment')
    s=elf.sections[i]
    require(s[1]==8 and s[2]&3==3,'slot not allocated writable NOBITS')
    r=extent(a,z); bss=elf.region('.bss')
    require(inside(r,bss) and inside(bss,RAM) and s==elf.byname['.bss'],'not linker BSS')
    heap=tuple(elf.sym(x)[1] for x in ('__heap_base__','__heap_end__'))
    require(bss[1]<=heap[0]<heap[1]==RAM[1],'heap geometry')
    protected=[elf.region('.stacks'),elf.region('.data'),heap]
    for n,v,size,ty,idx in elf.symbols:
        if n!=name and ty==1 and size and v>=RAM[0] and v<RAM[1]:protected.append(extent(v,size))
    require(not any(overlap(r,x) for x in protected),'overlap with protected object')
    return {'address':a,'size':z,'m4_sha256':sha(path),'bss':bss,'heap':heap,'protected_extents':len(protected)}

def emit(m4,header,manifest):
    r=check_m4(m4)
    require(not header.exists() and not manifest.exists(),'refuse overwrite')
    header.write_text('#pragma once\n// Generated from verified linked M4 ELF. Revalidate after final link.\n#define F12_FIXED_ADDRESS 0x%08xu\n'%r['address'])
    manifest.write_text(json.dumps(r,indent=2)+'\n')
    return r

def verify(m4,m0,manifest):
    r=check_m4(m4); old=json.loads(manifest.read_text())
    require(json.loads(json.dumps(r))==old,'M4 layout/ELF changed after address generation')
    elf=Elf(m0)
    require(elf.value32('shared_memory')==0x10090000,'M0 shared reference')
    require(tuple(elf.sym(x)[1] for x in ('__ram_start__','__ram_end__'))==(0x20000000,0x20010000),'M0 RAM')
    require(elf.value32('f12_native_slot_address')==r['address'],'M0 linked address mismatch')
    return dict(r,m0_sha256=sha(m0),status='STATIC_LINK_ADDRESS_PASS; RUNTIME_NOT_TESTED')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__); sub=p.add_subparsers(dest='action',required=True)
    a=sub.add_parser('emit');a.add_argument('m4',type=Path);a.add_argument('header',type=Path);a.add_argument('manifest',type=Path)
    a=sub.add_parser('verify');a.add_argument('m4',type=Path);a.add_argument('m0',type=Path);a.add_argument('manifest',type=Path)
    a=p.parse_args()
    print(json.dumps(emit(a.m4,a.header,a.manifest) if a.action=='emit' else verify(a.m4,a.m0,a.manifest),indent=2))
