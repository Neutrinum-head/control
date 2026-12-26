#!/usr/bin/env python3
"""Pro-only diagnostic packaging. No device writes, no release PPMA output.
Independent ELF reconstruction adapted from pinned P06E4C1 reexport.
The stock 32 KiB validators and release paths remain unmodified.
"""
import argparse, hashlib, json, os, pathlib, re, shutil, struct, subprocess, sys, tempfile

SDK=pathlib.Path(__file__).resolve().parents[2]
# The portable geometry selftest may use the original modules. Native
# qualification must use the verified target-specific validator staging.
VALIDATORS=pathlib.Path("migration_sdk") if pathlib.Path("migration_sdk").is_dir() else SDK
sys.path.insert(0,str(VALIDATORS/"p06e4c1"))
import validate_combined as c
m0,m4,arm=c.m0,c.m4,c.arm
require=c.require
RESERVE_TEXT=os.environ.get("NEPTUN_ZERO6_BENCH_RESERVE","2048")
require(RESERVE_TEXT in ("2048","1164","1104","740","724","716","468","320","248","204","24"),"invalid bench reserve policy")
if RESERVE_TEXT=="24":
    require(os.environ.get("NEPTUN_BUILD_ROLE")=="indicator" and os.environ.get("NEPTUN_G10_BENCH")=="1"
            and all(os.environ.get("NEPTUN_"+v+"_BENCH")!="1" for v in ("G01","G08","G09")),
            "24 B is G10 indicator bench only")
else:
    require(os.environ.get("NEPTUN_G10_BENCH")!="1","G10 scope requires exactly 24 B")
if RESERVE_TEXT=="204":
    require(os.environ.get("NEPTUN_BUILD_ROLE")=="indicator" and os.environ.get("NEPTUN_G09_BENCH")=="1" and os.environ.get("NEPTUN_G08_BENCH")!="1",
            "204 B is G09 indicator bench only")
if RESERVE_TEXT=="248":
    require(os.environ.get("NEPTUN_BUILD_ROLE")=="indicator" and os.environ.get("NEPTUN_G08_BENCH")=="1",
            "248 B is G08 indicator bench only")
if RESERVE_TEXT=="320":
    require(os.environ.get("NEPTUN_BUILD_ROLE")=="indicator" and os.environ.get("NEPTUN_G01_BENCH")=="1",
            "320 B is G01 indicator bench only")
RESERVE=int(RESERVE_TEXT)
BASE=0x10080000
APP="neptun_indicator"
TAG=b"NIN1"
def region_limit(image_bytes):
    # Physical bank, checksum and mandatory reserve; four-byte PPMA geometry.
    require(isinstance(image_bytes,int) and 8<=image_bytes<=65536-4-RESERVE and image_bytes%4==0,
            "M4 image extent")
    return (65536-image_bytes-4-RESERVE)&~3

def extended_link_applicable(image_bytes):
    # The Pro diagnostic route is distinct from the stock 32 KiB route.
    # Admission depends only on the measured physical budget, never the
    # size of a previous M0 build. This does NOT certify the current M0.
    return region_limit(image_bytes)>32768

def sha(data):
    return hashlib.sha256(data).hexdigest()

def reexport(a,b,app,image,tag,limit):
    """P04 probe rules retained; combined-base relocation and tag/offset added."""
    section=".external_app_"+app
    v,raw,_,veneers,calls,issues,_=arm.inspect(b,section)
    idx=b.idx[section]
    require(not issues,"branch target mismatch")
    require(84<=len(raw)<=limit and len(raw)%4==0,"M0 section size/alignment")
    require(raw[76:80]==tag and raw[80:84]==bytes(4),"ELF M4 tag/offset")
    require(len(image)%4==0 and len(image)>=8 and len(raw)+len(image)+4+RESERVE<=m4.LIMIT,"combined size/alignment")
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
def check_package(blob,expected,image,limit):
    require(88<=len(blob)<=65536-RESERVE and len(blob)%4==0,"combined size/alignment")
    require(m0.sum32(blob)==0,"checksum")
    base,entry,header,version=struct.unpack_from("<4I",blob)
    off=struct.unpack_from("<I",blob,80)[0]
    require(header==3 and version==0xf30eccf7,"PPMA version")
    require(blob[76:80]==TAG,"M4 tag")
    require(84<=off<=limit and off%4==0 and off<len(blob)-4,"M4 offset")
    require(len(image)>=8 and len(image)%4==0 and blob[off:-4]==image,"M4 payload")
    require(base==BASE+len(image),"M0 base")
    require(entry&1 and base<=entry&~1 and (entry&~1)+2<=base+off,"M0 entry")
    require(off+len(image)+4+RESERVE<=65536,"physical reserve")
    require(blob==expected,"independent ELF reconstruction mismatch")
    # Pinned loader copies M0 first, then M4 plus checksum. The latter
    # overlaps exactly the already consumed memory_location header word.
    ram=bytearray(65536)
    start=len(image)
    ram[start:start+off]=blob[:off]
    ram[:len(blob)-off]=blob[off:]
    require(len(ram)==65536 and ram[:start]==image,"loader M4 copy")
    require(ram[start:start+4]==blob[-4:],"loader checksum overlap")
    require(ram[start+4:start+off]==blob[4:off],"loader M0 body")
    return {"loader_model":"PASS","shared_reserve_bytes":65536-len(blob),
            "m0_bytes":off,"m4_bytes":len(image),"ppma_bytes":len(blob),
            "sha256":sha(blob)}

def fixed_checksum(blob):
    data=bytearray(blob)
    struct.pack_into("<I",data,len(data)-4,0)
    struct.pack_into("<I",data,len(data)-4,(-m0.sum32(data))&0xffffffff)
    return bytes(data)

def negative_tests(blob,image,limit):
    def mutate(offset,value):
        data=bytearray(blob)
        struct.pack_into("<I",data,offset,value)
        return fixed_checksum(data)
    base,entry=struct.unpack_from("<II",blob)
    off=struct.unpack_from("<I",blob,80)[0]
    data=bytearray(blob)
    data[84]^=1
    cases=[
        ("checksum",blob[:-1]+bytes([blob[-1]^1])),
        ("base",mutate(0,base+4)),
        ("entry_even",mutate(4,entry&~1)),
        ("entry_outside",mutate(4,base+off+1)),
        ("version",mutate(12,0)),
        ("tag",mutate(76,0)),
        ("offset_unaligned",mutate(80,off-1)),
        ("offset_outside",mutate(80,limit+4)),
        ("m0_body",fixed_checksum(data)),
        ("m4_body",mutate(off,struct.unpack_from("<I",blob,off)[0]^1)),
    ]
    for name,invalid in cases:
        require(invalid!=blob,"fixture did not change")
        try:
            check_package(invalid,blob,image,limit)
        except ValueError:
            continue
        raise ValueError("negative accepted: "+name)
    return len(cases)

def selftest():
    # Explicitly synthetic extended image; not executable on hardware.
    image=bytes(24*1024)
    off=36*1024
    base=BASE+len(image)
    blob=bytearray(off+len(image)+4)
    struct.pack_into("<4I",blob,0,base,base+85,3,0xf30eccf7)
    blob[76:80]=TAG
    struct.pack_into("<I",blob,80,off)
    blob=fixed_checksum(blob)
    report=check_package(blob,blob,image,37*1024)
    require(report["shared_reserve_bytes"]==4092,"selftest reserve")
    count=negative_tests(blob,image,37*1024)
    try:
        check_package(blob,blob,image,32768)
    except ValueError:
        count+=1
    else:
        raise ValueError("stock region accepted extended image")
    # Exact byte budget: exercise every aligned M4 extent, including
    # one-word edges on both sides of historical M0 and stock limits.
    geometry=0
    for size in range(8,65536-4-RESERVE+1,4):
        exact=region_limit(size)
        require(exact%4==0 and exact+size+4+RESERVE==65536,"exact region")
        require(exact+4+size+4+RESERVE>65536,"one-word overflow")
        require(extended_link_applicable(size)==(exact>32768),"extended route applicability")
        geometry+=1
    delta=2048-RESERVE
    require(region_limit(28560)==34924+delta and region_limit(28564)==34920+delta,"F18 boundary")
    require(extended_link_applicable(28560) and extended_link_applicable(28564),
            "F18 is historical telemetry, not an admission gate")
    require(region_limit(28588)==34896+delta and extended_link_applicable(28588),
            "historical #613 physical link admission")
    require(region_limit(30712+delta)==32772 and extended_link_applicable(30712+delta),
            "one word above stock")
    require(region_limit(30716+delta)==32768 and not extended_link_applicable(30716+delta) and
            region_limit(30720+delta)==32764 and not extended_link_applicable(30720+delta),
            "stock or smaller budget must not enter extended route")
    # An exactly filled physical budget may pass; a one-word larger image must fail.
    edge_limit=region_limit(len(image))
    edge=bytearray(edge_limit+len(image)+4)
    struct.pack_into("<4I",edge,0,base,base+85,3,0xf30eccf7)
    edge[76:80]=TAG
    struct.pack_into("<I",edge,80,edge_limit)
    edge=fixed_checksum(edge)
    require(check_package(edge,edge,image,edge_limit)["shared_reserve_bytes"]==RESERVE,"exact reserve")
    oversized=bytearray(edge_limit+4+len(image)+4)
    oversized[:84]=edge[:84]
    struct.pack_into("<I",oversized,80,edge_limit+4)
    oversized=fixed_checksum(oversized)
    try:
        check_package(oversized,oversized,image,edge_limit+4)
    except ValueError:
        pass
    else:
        raise ValueError("one-word reserve violation accepted")
    print(json.dumps({"status":"PRO_P2_SYNTHETIC_PASS","negative_fixtures":count,
                      "geometry_checks":geometry,
                      "scope":"synthetic package geometry only"}))

def run(limit):
    require(not sys.flags.optimize,"Python optimization forbidden")
    require(VALIDATORS==pathlib.Path("migration_sdk"),"n_261211 verified validators required")
    root=pathlib.Path("mayhem").resolve()
    ev=pathlib.Path("evidence")
    appdir=root/"build/firmware/application"
    elf=appdir/"application.elf"
    pp=appdir/(APP+".ppma")
    require(not pp.exists(),"stale PPMA")
    ref=pathlib.Path("reference/mayhem/build/firmware/application/application.elf")
    require(sha(ref.read_bytes())==m0.REF_SHA,"reference ELF")
    p0=json.loads((ev/"pro_p0_budget.json").read_text())
    require(p0["status"]=="PRO_P0_BUDGET_MEASURED","P0 required")
    image=(root/"build/firmware/baseband/NIN1.bin").read_bytes()
    reconstructed,_=m4.inspect_elf((root/"build/firmware/baseband/baseband_neptun_indicator.elf").read_bytes())
    require(image==reconstructed and sha(image)==p0["m4_sha256"],"M4 image evidence")
    require(limit==region_limit(len(image)) and 32768<limit<65536,"bounded PRO region")
    require(re.search(r"^BOARD:[^=]+=PRALINE$", (root/"build/CMakeCache.txt").read_text(),re.M),"PRALINE required")
    ld=(appdir/"external/external.ld").read_text()
    hits=re.findall(r"^\s*ram_external_app_neptun_indicator\s+\(rwx\)\s*:\s*org\s*=\s*0x[0-9A-Fa-f]+,\s*len\s*=\s*(\d+)[ \t]*$",ld,re.M)
    require(hits==[str(limit)],"extended linker mismatch")
    a,b=arm.ELF(ref),arm.ELF(elf)
    expected,details=reexport(a,b,APP,image,TAG,limit)
    require(len(expected)<=65536-RESERVE,"expected package budget")
    # Run the pinned upstream packer in an isolated temporary tool directory.
    # It processes only INDICATOR; no tracked SDK source or stock limit changes.
    tools=root/"firmware/tools"
    try:
        with tempfile.TemporaryDirectory(prefix="pro_p2_",dir=root/"build") as temp:
            t=pathlib.Path(temp)
            for name in ("export_external_apps.py","external_app_info.py","elf_info.py"):
                shutil.copyfile(tools/name,t/name)
            info=t/"external_app_info.py"
            source=info.read_text()
            anchor="maximum_application_size = 32*1024"
            require(source.count(anchor)==1,"pinned exporter anchor")
            info.write_text(source.replace(anchor,"maximum_application_size = "+str(limit)))
            script="/havoc/"+str((t/"export_external_apps.py").relative_to(root))
            # No root-owned __pycache__ in the host-owned temporary directory.
            cmd=["docker","run","--rm","--network","none","-e","PYTHONDONTWRITEBYTECODE=1","-v",str(root)+":/havoc",
                 "--entrypoint","/bin/sh","neptun-toolchain:infra01","-ec",
                 "python3 "+script+" /havoc/build/firmware/application arm-none-eabi-objcopy arm-none-eabi-readelf 65536 "+APP]
            result=subprocess.run(cmd,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True)
            (ev/"pro_p2_export.log").write_text(result.stdout)
            require(result.returncode==0 and pp.is_file(),"upstream exporter failed")
            require("WARNING:" not in result.stdout,"upstream exporter warning")
            blob=pp.read_bytes()
            report=check_package(blob,expected,image,limit)
            report.update(status="PRO_P2_DIAGNOSTIC_PASS",negative_fixtures=negative_tests(blob,image,limit),
                          independent_reconstruction=details,scope="static package diagnostic only",
                          release_allowed=False)
            (ev/"pro_p2_package.json").write_text(json.dumps(report,indent=2)+"\n")
            # Retain exact diagnostic bytes, not a hardware-release filename.
            stage=ev/"pro_p2_candidate.ppma.unqualified"
            require(not stage.exists(),"stale diagnostic candidate")
            stage.write_bytes(blob)
            require(sha(stage.read_bytes())==report["sha256"],"staged digest")
            print(json.dumps(report,indent=2))
    finally:
        # This diagnostic does not produce a deployable artifact.
        pp.unlink(missing_ok=True)
        (appdir/("external_app_"+APP+".himg")).unlink(missing_ok=True)

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--selftest",action="store_true")
    parser.add_argument("--limit",type=int)
    args=parser.parse_args()
    if args.selftest:
        selftest()
    else:
        require(args.limit is not None,"explicit diagnostic limit required")
        run(args.limit)
