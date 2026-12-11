#!/usr/bin/env python3
"""E4C2 candidate gate; reuses qualified reference checks without edits."""
import json,pathlib,sys,subprocess,struct
SDK=pathlib.Path(__file__).resolve().parents[2]
VALIDATORS=pathlib.Path("migration_sdk")
assert VALIDATORS.is_dir(),"verified n_261211 reference required"
sys.path.insert(0,str(VALIDATORS/"p06e4c1"))
import validate_combined as c
m0,m4,arm=c.m0,c.m4,c.arm
refroot=pathlib.Path("reference")
candroot=pathlib.Path("mayhem/build/firmware")
ev=pathlib.Path("evidence")
app="neptun_indicator";tag=b"NIN1"
def common_evidence():
    req=c.require
    ref=c.unique(refroot,"application.elf")
    cand=candroot/"application/application.elf"
    req(c.sha(ref.read_bytes())==m0.REF_SHA,"reference ELF")
    a,b=arm.ELF(ref),arm.ELF(cand)
    main=m0.main_layout(a,b,ref,cand)
    regress=[arm.compare(a,b,".external_app_"+n) for n in m0.APPS]
    req(all(x["pass"] for x in regress),"M0 regression")
    p=candroot/"baseband/baseband_neptun_indicator.elf"
    image,_=m4.inspect_elf(p.read_bytes())
    req(image==(candroot/"baseband/NIN1.bin").read_bytes(),"M4 BIN mismatch")
    core,static=m4.layout(m4.read_symbols(subprocess.check_output(["readelf","-sW",str(p)],text=True)))
    req(core>=65536,"nominal M4 CORE below diagnostic budget")
    baseline=c.abi_evidence(pathlib.Path("abi_reference"))
    req(baseline["manifest_sha256"]=="4cffc629dd3e4c3a8d621efd9c84f26eed9cc5a0a1a32e350076e8258c0ba9ff","ABI baseline digest")
    fresh=c.abi_evidence(ev/"abi_common")
    req(fresh==baseline,"fresh common ABI differs")
    for cpu in ("m0","m4"):
        d=ev/"abi_candidate"
        raw=(d/("abi_"+cpu+".bin")).read_bytes()
        obj=arm.ELF(d/("abi_"+cpu+".o"))
        vals=json.loads((d/("abi_"+cpu+".json")).read_text())
        refvals=json.loads(c.unique(pathlib.Path("abi_reference"),"abi_"+cpu+".json").read_text())
        req(vals==refvals and len(raw)==393*4,"candidate ABI differs "+cpu)
        req(tuple(vals.values())==struct.unpack("<"+"I"*393,raw) and obj.sec(".neptun_abi")[1]==raw,"candidate ABI evidence mismatch")
    report={"main":main,"regression_apps":len(regress),
            "regression_bl":sum(x["call_count"] for x in regress),"abi":baseline,
            "candidate_tu_abi":393,"m4_nominal_core":core,"m4_static_ram":static}
    return a,b,image,report

def run():
    a,b,image,report=common_evidence()
    blob=(candroot/"application/neptun_indicator.ppma").read_bytes()
    expected,combined=c.reexport(a,b,app,image,tag)
    loader=c.check_package(blob,expected,image,tag)
    c.APP=app
    negatives=c.negative(a,b,blob,image,tag)
    return dict(report,status="A08_COMBINED_STATIC_PASS",
            combined=combined,loader=loader,negative_fixtures=negatives,
            scope="static only; functional completeness and lifecycle hardware NOT TESTED")
if __name__=="__main__":
    try:
        result=run()
    except (OSError,ValueError,KeyError,TypeError,IndexError,AssertionError,struct.error,subprocess.CalledProcessError) as e:
        result={"status":"REJECTED","reason":str(e)}
    (ev/"A08_combined_report.json").write_text(json.dumps(result,indent=2)+"\n")
    print(json.dumps(result,indent=2))
    sys.exit(int(result["status"]!="A08_COMBINED_STATIC_PASS"))
