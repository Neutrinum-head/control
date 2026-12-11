#!/usr/bin/env python3
"""F6 candidate gate for scoped virtual M0 window; physical cap unchanged."""
import json,pathlib,sys,subprocess,struct,copy
SDK=pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0,str(SDK/"p06e4c1"))
import validate_combined as c
m0,m4,arm=c.m0,c.m4,c.arm
from adaptive_budget import VIRTUAL as F6_VIRTUAL,PHYSICAL,RESERVE,CHECKSUM,evaluate
require=c.require
sha=c.sha
LIMIT=m4.LIMIT
CODE=m4.CODE
span=m4.span
sum32=m4.sum32
unpack=m4.unpack
require(LIMIT==PHYSICAL,"wrong physical budget")
def reexport(a,b,app,image,tag):
    """P04 probe rules retained; combined-base relocation and tag/offset added."""
    section=".external_app_"+app
    v,raw,_,veneers,calls,issues,_=arm.inspect(b,section)
    idx=b.idx[section]
    require(not issues,"branch target mismatch")
    require(84<=len(raw)<=F6_VIRTUAL and len(raw)%4==0,"M0 section size/alignment")
    require(raw[76:80]==tag and raw[80:84]==bytes(4),"ELF M4 tag/offset")
    require(len(image)%4==0 and len(image)>=8 and len(raw)+len(image)+4<=m4.LIMIT,"combined size/alignment")
    budget=evaluate(len(raw),len(image))
    base=m0.BASE+len(image)
    exported=bytearray(raw)
    refsyms={(name,val,size,info,a.names[si]) for name,val,size,info,si in a.syms
             if 0<si<len(a.sh) and a.sh[si][2]&2 and not a.names[si].startswith(".external_app")}
    local=imports=0
    seen=set()
    for address,t,s in b.rel(section):
        name,val,size,info,si=s
        o=address-v
        require(t in (2,10),"unsupported relocation "+str(t))
        require(0<=o<=len(raw)-4 and o not in seen,"invalid relocation offset")
        seen.add(o)
        require(0<si<len(b.sh),"undefined/absolute symbol: "+name)
        sn=b.names[si]
        if si==idx:
            local+=1
            require(v<=val&~1<v+len(raw),"local symbol outside image")
            if t==2:
                p=struct.unpack_from("<I",raw,o)[0]
                require(v<=p&~1<v+len(raw),"local ABS32 outside image")
                struct.pack_into("<I",exported,o,base+p-v)
            else:
                target=arm.bltarget(raw,o,v)
                require(target not in (v+i for i in veneers),"local BL via veneer unsupported")
                require(arm.bltarget(raw,o,base)==base+(target-v),"rebased local BL mismatch")
        else:
            imports+=1
            require((name,val,size,info,sn) in refsyms,"nonbaseline import: "+name)
            require(b.sh[si][2]&2 and not sn.startswith(".external_app"),"non-main reference")
            if t==2:
                p=struct.unpack_from("<I",raw,o)[0]
                sv,ss=b.sh[si][3],b.sh[si][5]
                require(sv<=p&~1<sv+ss,"ABS32 outside reference section")
            else:
                target=arm.bltarget(raw,o,v)
                require(target-v in veneers,"external BL without veneer")
                require(arm.bltarget(raw,o,base)==base+(target-v),"rebased veneer BL mismatch")
    for i,h in enumerate(b.sh):
        if h[1]!=9 or h[7]==idx or h[7]>=len(b.sh) or not b.sh[h[7]][2]&2: continue
        for address,info in struct.iter_unpack("<II",b.data(i)):
            require(b.syms[info>>8][4]!=idx,"incoming allocated relocation to candidate")
    used={target for _,target,is_veneer in calls.values() if is_veneer}
    require(all(target&~1 in used for _,target in veneers.values()),"unreferenced veneer target")
    struct.pack_into("<I",exported,0,base)
    struct.pack_into("<I",exported,80,len(raw))
    exported.extend(image)
    exported.extend(struct.pack("<I",(-m0.sum32(exported))&0xffffffff))
    return bytes(exported),{"local_relocations":local,"baseline_relocations":imports,
                          "veneers":len(veneers),"m0_bytes":len(raw),"m4_bytes":len(image),
                          "m0_base":hex(base),"ppma_bytes":len(exported),"sha256":sha(exported),
                          "combined_reserve":budget["combined_reserve"],"allowed_m0":budget["allowed_m0"]}

def package(b,image,tag):
    require(88<=len(b)<=LIMIT and sum32(b)==0,"PPMA size/checksum")
    base,entry,header,version=unpack("<4I",b,0)
    off=unpack("<I",b,80)[0]
    require(header==3 and version==0x1021a7a0,"PPMA version")
    require(len(tag)==4 and tag!=bytes(4) and b[76:80]==tag,"M4 tag")
    require(84<=off<=F6_VIRTUAL and off%4==0 and off<len(b)-4,"M4 offset")
    require(b[off:-4]==image,"M4 payload differs from ELF")
    require(base==CODE+len(image),"M0 base")
    require(entry&1 and span(entry&~1,2,base,base+off),"M0 entry")
    # Loader copies checksum with M4: full footprint includes final four bytes.
    require(off+len(image)+4<=LIMIT,"combined footprint")
    evaluate(off,len(image))

# Stock qualification modules are unchanged on disk.
c.reexport=reexport
m4.package=package
refroot=pathlib.Path("reference")
candroot=pathlib.Path("mayhem/build/firmware")
ev=pathlib.Path("evidence")
app="neptun_ui_lab";tag=b"NME2"
def run():
    req=c.require
    ref=c.unique(refroot,"application.elf")
    cand=candroot/"application/application.elf"
    req(c.sha(ref.read_bytes())==m0.REF_SHA,"reference ELF")
    a,b=arm.ELF(ref),arm.ELF(cand)
    try:
        main=m0.main_layout(a,b,ref,cand)
    except ValueError:
        # Preserve the exact strict rejection and collect full evidence, including
        # ELF visibility, rather than guessing from a generic error message.
        delta=m0.compare(m0.load("readelf",ref),m0.load("readelf",cand))
        (ev/"F6_main_layout_delta.json").write_text(json.dumps(delta,indent=2)+"\n")
        print(json.dumps({k:delta[k] for k in ("symbol_counts","changed_symbols","missing_symbols","added_symbols")},indent=2))
        raise
    regress=[arm.compare(a,b,".external_app_"+n) for n in m0.APPS]
    req(all(x["pass"] for x in regress),"M0 regression")
    p=candroot/"baseband/baseband_neptun_memory.elf"
    image,_=m4.inspect_elf(p.read_bytes())
    req(image==(candroot/"baseband/NME2.bin").read_bytes(),"M4 BIN mismatch")
    core,static=m4.layout(m4.read_symbols(subprocess.check_output(["readelf","-sW",str(p)],text=True)))
    req(core>=65536,"nominal M4 CORE below diagnostic budget")
    baseline=c.abi_evidence(pathlib.Path("abi_reference"))
    req(baseline["manifest_sha256"]=="0e156abdae8afd3a89a64134aa8ac94851e4dcb69c63e4c31dd300b8e0e74db1","ABI baseline digest")
    fresh=c.abi_evidence(ev/"abi_common")
    req(fresh==baseline,"fresh common ABI differs")
    for cpu in ("m0","m4"):
        d=ev/"abi_candidate"
        raw=(d/("abi_"+cpu+".bin")).read_bytes()
        obj=arm.ELF(d/("abi_"+cpu+".o"))
        vals=json.loads((d/("abi_"+cpu+".json")).read_text())
        refvals=json.loads(c.unique(pathlib.Path("abi_reference"),"abi_"+cpu+".json").read_text())
        req(vals==refvals and len(raw)==387*4,"candidate ABI differs "+cpu)
        req(tuple(vals.values())==struct.unpack("<"+"I"*387,raw) and obj.sec(".neptun_abi")[1]==raw,"candidate ABI evidence mismatch")
    blob=(candroot/"application/neptun_ui_lab.ppma").read_bytes()
    expected,combined=c.reexport(a,b,app,image,tag)
    loader=c.check_package(blob,expected,image,tag)
    c.APP=app
    negatives=c.negative(a,b,blob,image,tag)
    req(len(blob)<=LIMIT and combined["m0_bytes"]<=F6_VIRTUAL,"F6 physical/virtual bound")
    budget=evaluate(combined["m0_bytes"],len(image))
    req(budget["ppma_bytes"]==len(blob),"adaptive size mismatch")
    req(budget["combined_reserve"]==combined["combined_reserve"],"adaptive reserve mismatch")
    # Construct a checksum-valid, correctly shaped fixture that consumes
    # the first four bytes of mandatory reserve. Keep all old negatives.
    bad_off=LIMIT-len(image)-CHECKSUM-RESERVE+4
    if bad_off<=F6_VIRTUAL:
        old_off=combined["m0_bytes"]
        over=bytearray(blob[:old_off]+bytes(bad_off-old_off)+blob[old_off:])
        struct.pack_into("<I",over,80,bad_off)
        c.rejection("F6 mandatory reserve overflow",lambda:package(c.fixed_checksum(over),image,tag),"adaptive reserve",negatives)
    else:
        # When virtual limit is tighter, exercise the reserve independently.
        c.rejection("F6 mandatory reserve arithmetic",lambda:evaluate(F6_VIRTUAL,LIMIT-F6_VIRTUAL-CHECKSUM-RESERVE+4),"adaptive reserve",negatives)
    over=bytearray(blob);struct.pack_into("<I",over,80,F6_VIRTUAL+4)
    c.rejection("F6 virtual overflow",lambda:package(c.fixed_checksum(over),image,tag),"M4 offset",negatives)
    over=blob+bytes(4*(1+(LIMIT-len(blob))//4))
    c.rejection("F6 combined overflow",lambda:package(over,image,tag),"PPMA size/checksum",negatives)
    return {"virtual_m0_limit":F6_VIRTUAL,"physical_combined_limit":LIMIT,"minimum_combined_reserve":RESERVE,"adaptive_budget":budget,"status":"E4C2_COMBINED_STATIC_PASS","main":main,"regression_apps":len(regress),
            "regression_bl":sum(x["call_count"] for x in regress),"abi":baseline,
            "candidate_tu_abi":387,"m4_nominal_core":core,"m4_static_ram":static,
            "combined":combined,"loader":loader,"negative_fixtures":negatives,
            "scope":"static only; stock telemetry and lifecycle hardware NOT TESTED"}
try:
    result=run()
except (OSError,ValueError,KeyError,TypeError,IndexError,AssertionError,struct.error,subprocess.CalledProcessError) as e:
    result={"status":"REJECTED","reason":str(e)}
(ev/"E4C2_report.json").write_text(json.dumps(result,indent=2)+"\n")
print(json.dumps(result,indent=2))
sys.exit(int(result["status"]!="E4C2_COMBINED_STATIC_PASS"))
