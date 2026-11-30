#!/usr/bin/env python3
"""E4C1 reference qualification. Read-only; not a release authorization."""
import argparse, copy, hashlib, json, pathlib, struct, subprocess, sys
SDK=pathlib.Path(__file__).resolve().parents[1]
for directory in ("p04","p06e4a","p06e4b"):
    sys.path.insert(0,str(SDK/directory))
import validate_m0 as m0
import audit_veneer as arm
import validate_m4_baseline as m4
import abi_probe as abi

APP="spec_an"
TAG=b"PSAN"
REF_PPMA="53cb3b55c7867141ab3d33f18b87024848777113bb6b4c30ea414d93f8a913e0"
REF_IMAGE="39e07049b7f8a56992a80340d4fea2393746a11e8a6875795db83c8b221cd344"
def require(ok,msg):
    if not ok: raise ValueError(msg)
def sha(x): return hashlib.sha256(x).hexdigest()
def unique(root,name):
    p=list(root.rglob(name))
    require(len(p)==1,"missing or ambiguous "+name)
    return p[0]
def abi_evidence(root):
    report=json.loads(unique(root,"E4B_report.json").read_text())
    require(report["status"]=="E4B_ABI_BASELINE_PASS" and report["fields_compared"]==387
            and report["negative_fixtures"]==12 and report["shared_size"]==6728
            and report["shared_alignment"]==8,"wrong ABI report")
    manifests=[]
    for core in ("m0","m4"):
        d=json.loads(unique(root,"abi_"+core+".json").read_text())
        raw=unique(root,"abi_"+core+".bin").read_bytes()
        obj=arm.ELF(unique(root,"abi_"+core+".o"))
        require(struct.unpack_from("<H",obj.b,16)[0]==1,"ABI object not relocatable")
        require(len(d)==387 and len(raw)==4*len(d),"ABI manifest length")
        require(obj.sec(".neptun_abi")[1]==raw,"ABI object/table mismatch")
        require(tuple(d.values())==struct.unpack("<"+"I"*len(d),raw),"ABI JSON/table mismatch")
        manifests.append(d)
    require(abi.validate(*manifests)==report["aliases"],"ABI alias report mismatch")
    require(manifests[0]["sizeof.SharedMemory"]==6728 and manifests[0]["alignof.SharedMemory"]==8,"ABI shared geometry mismatch")
    return {"entries":387,"negative_fixtures_prior_run":12,"shared_size":6728,
            "manifest_sha256":sha(json.dumps(manifests[0],sort_keys=True,separators=(",",":")).encode())}

def reexport(a,b,app,image,tag):
    """P04 probe rules retained; combined-base relocation and tag/offset added."""
    section=".external_app_"+app
    v,raw,_,veneers,calls,issues,_=arm.inspect(b,section)
    idx=b.idx[section]
    require(not issues,"branch target mismatch")
    require(84<=len(raw)<=32768 and len(raw)%4==0,"M0 section size/alignment")
    require(raw[76:80]==tag and raw[80:84]==bytes(4),"ELF M4 tag/offset")
    require(len(image)%4==0 and len(image)>=8 and len(raw)+len(image)+4<=m4.LIMIT,"combined size/alignment")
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
                          "m0_base":hex(base),"ppma_bytes":len(exported),"sha256":sha(exported)}
def check_package(blob,expected,image,tag):
    m4.package(blob,image,tag)
    require(blob==expected,"PPMA differs from independently re-exported ELF")
    off=struct.unpack_from("<I",blob,80)[0]
    # Model the actual copy order: M0 first; M4 and checksum second.
    # The checksum overlaps ONLY the first M0 header word.
    ram=bytearray(m4.LIMIT)
    start=len(image)
    ram[start:start+off]=blob[:off]
    ram[:len(blob)-off]=blob[off:]
    require(ram[:start]==image,"loader M4 copy mismatch")
    require(ram[start:start+4]==blob[-4:],"loader checksum overlap")
    require(ram[start+4:start+off]==blob[4:off],"loader M0 body mismatch")
    return {"checksum_overlap_bytes":4,"overlap":"M0 header memory_location only",
            "loaded_image_bytes":start+off,"scope":"copy model; no runtime proof"}
def fixed_checksum(blob):
    blob=bytearray(blob)
    struct.pack_into("<I",blob,len(blob)-4,0)
    struct.pack_into("<I",blob,len(blob)-4,(-m0.sum32(blob))&0xffffffff)
    return bytes(blob)
def mutated(blob,o,value):
    p=bytearray(blob);struct.pack_into("<I",p,o,value);return fixed_checksum(p)
def rejection(name,fn,reason,results):
    try: fn()
    except ValueError as exc:
        require(reason in str(exc),name+" rejected for unexpected reason: "+str(exc))
        results.append({"name":name,"status":"REJECTED","reason":str(exc)})
    else: raise ValueError("negative fixture accepted: "+name)

def negative(a,b,blob,image,tag):
    off=struct.unpack_from("<I",blob,80)[0]
    base,entry=struct.unpack_from("<II",blob)
    results=[]
    cases=[
      ("wrong checksum",blob[:-1]+bytes([blob[-1]^1]),"PPMA size/checksum"),
      ("wrong M0 base",mutated(blob,0,base+4),"M0 base"),
      ("even entry",mutated(blob,4,entry&~1),"M0 entry"),
      ("entry outside image",mutated(blob,4,base+off+1),"M0 entry"),
      ("wrong header version",mutated(blob,8,2),"PPMA version"),
      ("wrong app version",mutated(blob,12,0),"PPMA version"),
      ("wrong M4 tag",mutated(blob,76,0),"M4 tag"),
      ("unaligned M4 offset",mutated(blob,80,off-1),"M4 offset"),
      ("wrong M4 payload with valid checksum",mutated(blob,off+4,0),"M4 payload"),
    ]
    p=bytearray(blob);p[84]^=1
    cases.append(("wrong M0 body with valid checksum",fixed_checksum(p),"re-exported ELF"))
    for name,value,reason in cases:
        require(value!=blob,"fixture did not change "+name)
        rejection(name,lambda v=value:check_package(v,blob,image,tag),reason,results)
    section=".external_app_"+APP
    v,raw,idx=b.sec(section)
    # Alter one real local ABS32 word and one real relocation record in a copy of ELF.
    matches=[(addr,s) for addr,t,s in b.rel(section) if t==2 and s[4]==idx]
    require(matches,"no local ABS32 for negative fixture")
    addr,_=matches[0]
    changed=copy.copy(b);p=bytearray(b.b)
    struct.pack_into("<I",p,b.sh[idx][4]+addr-v,0)
    changed.b=bytes(p)
    rejection("ELF local ABS32 invalid",lambda:reexport(a,changed,APP,image,tag),"local ABS32 outside image",results)
    ri=b.idx[".rel"+section];p=bytearray(b.b)
    old=struct.unpack_from("<I",p,b.sh[ri][4]+4)[0]
    struct.pack_into("<I",p,b.sh[ri][4]+4,(old&~255)|255)
    changed=copy.copy(b);changed.b=bytes(p)
    rejection("ELF unsupported relocation",lambda:reexport(a,changed,APP,image,tag),"unsupported relocation",results)
    return results

def run(refroot,m4root,abiroot):
    require(not sys.flags.optimize,"do not use optimized Python")
    ref=unique(refroot,"application.elf")
    pp=unique(refroot,APP+".ppma")
    require(sha(ref.read_bytes())==m0.REF_SHA,"P01 ELF hash")
    require(sha(pp.read_bytes())==REF_PPMA,"P01 PPMA hash")
    # Reuse full E4A inventory qualification, including exact M4 payload match.
    e4a=m4.validate(m4root,refroot)
    ep=unique(m4root,"baseband_spec_an.elf")
    image,_=m4.inspect_elf(ep.read_bytes())
    require(sha(image)==REF_IMAGE and len(image)==14980,"wrong M4 reference image")
    syms=m4.read_symbols(subprocess.check_output(["readelf","-sW",str(ep)],text=True))
    core,static=m4.layout(syms)
    ab=abi_evidence(abiroot)
    a=arm.ELF(ref)
    # Baseline qualification only: both M0 inputs deliberately use P01.
    # E4C2 must compare an independently built candidate to this baseline.
    main=m0.main_layout(a,a,ref,ref)
    regress=[arm.compare(a,a,".external_app_"+n) for n in m0.APPS]
    require(all(x["pass"] for x in regress),"P04 baseline regressions")
    exported,report=reexport(a,a,APP,image,TAG)
    loader=check_package(pp.read_bytes(),exported,image,TAG)
    negatives=negative(a,a,exported,image,TAG)
    return {"status":"E4C1_REFERENCE_PASS","main":main,"regression_apps":len(regress),
            "regression_bl":sum(x["call_count"] for x in regress),"m4_inventory":e4a["report_layouts"],
            "m4_raw_elfs":e4a["raw_elfs"],"m4_nominal_core":core,"m4_static_ram":static,
            "abi":ab,"combined":report,"loader":loader,"negative_fixtures":negatives,
            "scope":"P01 combined reference only; candidate full firmware, independent IPC ABI comparison and hardware NOT TESTED"}
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ("reference","m4","abi","report"):p.add_argument(n,type=pathlib.Path)
    ns=p.parse_args()
    try:r=run(ns.reference,ns.m4,ns.abi)
    except (OSError,ValueError,KeyError,TypeError,IndexError,AssertionError,struct.error,subprocess.CalledProcessError) as exc:
        r={"status":"REJECTED","reason":str(exc)}
    ns.report.parent.mkdir(parents=True,exist_ok=True)
    ns.report.write_text(json.dumps(r,indent=2)+"\n")
    print(json.dumps(r,indent=2))
    return int(r["status"]!="E4C1_REFERENCE_PASS")
if __name__=="__main__":
    sys.exit(main())
