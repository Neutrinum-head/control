#!/usr/bin/env python3
"""E4C2 candidate gate; reuses qualified reference checks without edits."""
import json,pathlib,sys,subprocess,struct
SDK=pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0,str(SDK/"p06e4c1"))
import validate_combined as c
m0,m4,arm=c.m0,c.m4,c.arm
refroot=pathlib.Path("reference")
candroot=pathlib.Path("mayhem/build/firmware")
ev=pathlib.Path("evidence")
app="neptun_ui_lab";tag=b"HP08"
def run():
    req=c.require
    ref=c.unique(refroot,"application.elf")
    cand=candroot/"application/application.elf"
    req(c.sha(ref.read_bytes())==m0.REF_SHA,"reference ELF")
    a,b=arm.ELF(ref),arm.ELF(cand)
    main=m0.main_layout(a,b,ref,cand)
    regress=[arm.compare(a,b,".external_app_"+n) for n in m0.APPS]
    req(all(x["pass"] for x in regress),"M0 regression")
    p=candroot/"baseband/baseband_hunter_pro.elf"
    image,_=m4.inspect_elf(p.read_bytes())
    req(image==(candroot/"baseband/HP08.bin").read_bytes(),"M4 BIN mismatch")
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
    # F8.2 runtime allocation evidence: verify the relocated file-backed arena
    # is entirely within the app section and is distinct from the M4 payload.
    v,raw,idx=b.sec(".external_app_"+app)
    req(raw[16:32]==b"n-HUNTER F9.1".ljust(16,b"\0"),"F9.1 launcher metadata")
    def local_object(suffix,size):
        mangled="_ZN2ui12external_app13neptun_ui_labL"+str(len(suffix))+suffix+"E"
        matches=[(name,val,n,si) for name,val,n,info,si in b.syms if name in (suffix,mangled) and si==idx and n==size]
        req(len(matches)==1,"unique local runtime object "+suffix)
        _,val,n,_=matches[0]
        off=val-v
        req(off>=84 and off+n<=len(raw) and off%4==0,"runtime object range "+suffix)
        return off,raw[off:off+n]
    # Arena is now a member of the sole guarded View allocation, not file data.
    req(not any(name=="session_arena" or name.endswith("L13session_arenaE")
                for name,_,_,_,si in b.syms if si==idx),"obsolete file-backed arena")
    budget,raw_budget=local_object("runtime_budget",12)
    view_size,arena_size,page_bytes=struct.unpack("<III",raw_budget)
    req(arena_size==3572 and page_bytes==0 and arena_size<view_size<=14336,"runtime memory budget")
    runtime={"view_heap_bytes":view_size,"session_arena_bytes":arena_size,
             "session_arena_storage":"member of single guarded View allocation",
             "additional_page_heap_bytes":page_bytes,"minimum_post_alloc_reserve":2048,
             "scope":"allocation size, not actual free heap or stack"}
    c.APP=app
    negatives=c.negative(a,b,blob,image,tag)
    return {"status":"HP08_COMBINED_STATIC_PASS","main":main,"regression_apps":len(regress),
            "regression_bl":sum(x["call_count"] for x in regress),"abi":baseline,
            "candidate_tu_abi":387,"m4_nominal_core":core,"m4_static_ram":static,
            "combined":combined,"loader":loader,"runtime_budget":runtime,"negative_fixtures":negatives,
            "scope":"static only; stock telemetry and lifecycle hardware NOT TESTED"}
try:
    result=run()
except (OSError,ValueError,KeyError,TypeError,IndexError,AssertionError,struct.error,subprocess.CalledProcessError) as e:
    result={"status":"REJECTED","reason":str(e)}
(ev/"HP08_report.json").write_text(json.dumps(result,indent=2)+"\n")
print(json.dumps(result,indent=2))
sys.exit(int(result["status"]!="HP08_COMBINED_STATIC_PASS"))
