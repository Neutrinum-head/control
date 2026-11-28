#!/usr/bin/env python3
"""NEPTUN P04 candidate read-only M0 gate, pinned Mayhem n_261104 only.
No firmware writes; no DSP certification. Uses existing P02/P03 audit modules.
"""
import argparse, collections, datetime, hashlib, json, pathlib, struct, sys
from compare_main_elf import load, compare
from audit_veneer import ELF, inspect, compare as compare_veneer
REF_SHA='240e6a878373fa6b747864a62db08d1ea1e4ea0b89260faa9af25987ea4eeeab'
APPS=('calculator','font_viewer','mcu_temperature','spec_an','stopwatch')
STAMPS=((0xbdb83,11,'%b %d %Y'),(0xbdbaa,8,'%H:%M:%S'))
BASE=0x10080000

def require(ok,message):
    if not ok: raise ValueError(message)
def digest(b): return hashlib.sha256(b).hexdigest()
def sum32(b):
    require(len(b)%4==0,'not word aligned')
    return sum(x[0] for x in struct.iter_unpack('<I',b))&0xffffffff

def main_layout(a,b,pa,pb):
    x,y=load('readelf',pa),load('readelf',pb)
    r=compare(x,y)
    require(not any(r['symbol_counts'][k] for k in ('changed','missing','added')),'main symbol layout differs')
    require(set(x[0])==set(y[0]),'main section set differs')
    for n in x[0]:
        sa,sb=x[0][n],y[0][n]
        require({k:v for k,v in sa.items() if k!='sha256'}=={k:v for k,v in sb.items() if k!='sha256'},'main section metadata differs: '+n)
        if n!='.text': require(sa==sb,'main section bytes differ: '+n)
    v,ra,_=a.sec('.text');w,rb,_=b.sec('.text');require(v==w and len(ra)==len(rb),'text layout mismatch')
    ma,mb=bytearray(ra),bytearray(rb)
    for addr,length,fmt in STAMPS:
        o=addr-v
        for buf in (ma,mb):
            require(o>=0 and o+length<len(buf) and buf[o+length]==0,'invalid stamp location')
            datetime.datetime.strptime(buf[o:o+length].decode('ascii'),fmt)
            buf[o:o+length]=bytes(length)
    require(ma==mb,'unexplained .text byte difference')
    return {'main_symbols':r['symbol_counts']['reference'],'normalized_main_sections':'PASS'}

def probe(a,b,app,ppma):
    section='.external_app_'+app
    v,raw,norm,veneers,calls,issues,absrefs=inspect(b,section)
    idx=b.idx[section]; require(not issues,'branch target mismatch')
    require(len(raw)<=32768 and len(raw)>=84,'unsupported section size')
    require(len(raw)%4==0,'unaligned M0 section')
    refsyms={(name,val,size,info,a.names[si]) for name,val,size,info,si in a.syms if 0<si<len(a.sh) and a.sh[si][2]&2 and not a.names[si].startswith('.external_app')}
    main_count=local_count=0; seen=set(); exported=bytearray(raw)
    for address,t,s in b.rel(section):
        name,val,size,info,si=s; o=address-v
        require(t in (2,10),f'unsupported relocation {t}')
        require(0<=o<=len(raw)-4 and o not in seen,'invalid relocation offset');seen.add(o)
        require(0<si<len(b.sh),'undefined/absolute symbol: '+name)
        sn=b.names[si]
        if si==idx:
            local_count+=1
            require(v<=val&~1<v+len(raw),'local symbol outside image')
            if t==2:
                p=struct.unpack_from('<I',raw,o)[0]
                require(v<=p&~1<v+len(raw),'local ABS32 outside image')
                struct.pack_into('<I',exported,o,BASE+p-v)
        else:
            main_count+=1
            require((name,val,size,info,sn) in refsyms,'nonbaseline import: '+name)
            require(b.sh[si][2]&2 and not sn.startswith('.external_app'),'non-main reference')
            if t==2:
                p=struct.unpack_from('<I',raw,o)[0]; sbase=b.sh[si][3]; ssize=b.sh[si][5]
                require(sbase<=p&~1<sbase+ssize,'ABS32 outside reference section')
    # Reject inbound references from any other allocated section, not just .text.
    for i,h in enumerate(b.sh):
        if h[1]!=9 or h[7]==idx or h[7]>=len(b.sh) or not b.sh[h[7]][2]&2: continue
        for address,info in struct.iter_unpack('<II',b.data(i)):
            require(b.syms[info>>8][4]!=idx,'incoming allocated relocation to candidate')
    # Veneers must point to actual verified BL targets, not arbitrary locations.
    used={target for _,target,is_veneer in calls.values() if is_veneer}
    require(all(target&~1 in used for _,target in veneers.values()),'unreferenced veneer target')
    require(raw[76:84]==bytes(8),'M4 not supported')
    struct.pack_into('<I',exported,0,BASE)
    exported+=struct.pack('<I',(-sum32(exported))&0xffffffff)
    x=ppma.read_bytes();require(x==exported,'PPMA does not match re-exported ELF')
    base,entry,header,version=struct.unpack_from('<4I',x)
    require(base==BASE and entry&1 and BASE<=entry&~1<BASE+len(x)-4 and header==3 and version==0x1021a7a0 and sum32(x)==0,'invalid PPMA header/checksum')
    return {'local_relocations':local_count,'baseline_relocations':main_count,'veneer_count':len(veneers),'size':len(x),'sha256':digest(x)}

def validate(ref,candidate,app,ppma):
    require(not sys.flags.optimize,'do not use optimized Python')
    require(digest(ref.read_bytes())==REF_SHA,'wrong reference ELF hash')
    a,b=ELF(ref),ELF(candidate)
    r=main_layout(a,b,ref,candidate)
    regress=[compare_veneer(a,b,'.external_app_'+n) for n in APPS]
    require(all(x['pass'] for x in regress),'M0 regression failed')
    r['regression_apps']=len(regress);r['regression_bl']=sum(x['call_count'] for x in regress)
    r['probe']=probe(a,b,app,ppma)
    r['status']='M0_STATIC_PASS';r['scope']='Pinned neutral M0; five regression sections; not full firmware/M4/physical test'
    return r

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('reference',type=pathlib.Path);p.add_argument('candidate',type=pathlib.Path);p.add_argument('app');p.add_argument('ppma',type=pathlib.Path);ns=p.parse_args()
    try: print(json.dumps(validate(ns.reference,ns.candidate,ns.app,ns.ppma),indent=2));return 0
    except (OSError,ValueError,KeyError,IndexError,AssertionError,struct.error) as e:
        print(json.dumps({'status':'REJECTED','reason':str(e)},indent=2));return 1
if __name__=='__main__':sys.exit(main())
