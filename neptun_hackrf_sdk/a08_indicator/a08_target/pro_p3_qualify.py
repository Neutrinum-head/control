#!/usr/bin/env python3
"""Pro-only combined static gate; no firmware flash or device access."""
import argparse,copy,hashlib,json,pathlib,re,struct,subprocess,sys
import pro_p2_package as p2
import validate_candidate as v

ev=pathlib.Path("evidence")
root=pathlib.Path("mayhem")
appdir=root/"build/firmware/application"
elf=appdir/"application.elf"
def docker(script,extra=()):
    cmd=["docker","run","--rm","--network","none","-e","VERSION_STRING=n_261211",
         "-v",str(root.resolve())+":/havoc",*extra,
         "--entrypoint","/bin/sh","neptun-toolchain:infra01","-ec",script]
    return subprocess.run(cmd,check=True)
def run(limit):
    req=p2.require
    req(not sys.flags.optimize,"Python optimization forbidden")
    stage=ev/"pro_p2_candidate.ppma.unqualified"
    blob=stage.read_bytes()
    p=json.loads((ev/"pro_p2_package.json").read_text())
    req(p["status"]=="PRO_P2_DIAGNOSTIC_PASS" and p2.sha(blob)==p["sha256"],"P2 candidate")
    elf_hash=p2.sha(elf.read_bytes())
    # Full stock firmware and applications from the same extended ELF.
    # Suppress only the candidate in the normal exporter: its own isolated
    # Pro exporter has already been independently checked. Restore exact SDK.
    exporter=root/"firmware/tools/export_external_apps.py"
    original=exporter.read_bytes()
    anchor=b"for external_image_prefix in args[4:]:\n"
    req(original.count(anchor)==1,"pinned stock exporter loop")
    changed=original.replace(anchor,anchor+b'\tif external_image_prefix == "neptun_indicator":\n\t\tcontinue\n')
    ld=appdir/"external/external.ld"
    linker=ld.read_bytes()
    req(not (appdir/"neptun_indicator.ppma").exists(),"unexpected candidate output")
    try:
        exporter.write_bytes(changed)
        docker("cd /havoc && cmake --build build --target firmware -- -j2",
               ("-v",str(pathlib.Path("neptun_hackrf_sdk").resolve())+":/sdk:ro",
                "-v","/tmp/a08-core-pin:/core_pin:ro"))
    finally:
        exporter.write_bytes(original)
        req(exporter.read_bytes()==original,"stock exporter restore")
    req(ld.read_bytes()==linker,"extended linker regenerated")
    req(p2.sha(elf.read_bytes())==elf_hash,"firmware rebuilt different application ELF")
    req(not (appdir/"neptun_indicator.ppma").exists(),"stock exporter produced candidate")
    subprocess.run([sys.executable,"migration_sdk/p05/firmware_qa.py","A08_pro_firmware_qa.json"],check=True)
    subprocess.run([sys.executable,str(pathlib.Path(__file__).with_name("root_link_audit.py")),"--pro-limit",str(limit)],check=True)
    # Same ABI probes and exact comparison used by the stock path.
    for name in ("abi_common","abi_candidate"):
        (ev/name).mkdir(exist_ok=True)
    sdk=pathlib.Path("neptun_hackrf_sdk").resolve()
    docker("python3 /sdk/a08_indicator/a08_target/common_abi.py",
           ("-v",str(pathlib.Path("migration_sdk/p06e4b").resolve())+":/abi_sdk:ro","-v",str(sdk)+":/sdk:ro",
            "-v",str((ev/"abi_common").resolve())+":/evidence"))
    docker("python3 /sdk/a08_indicator/a08_target/candidate_abi.py",
           ("-v",str(pathlib.Path("migration_sdk/p06e4b").resolve())+":/abi_sdk:ro","-v",str(sdk)+":/sdk:ro",
            "-v","/tmp/a08-core-pin:/core_pin:ro","-v",str((ev/"abi_candidate").resolve())+":/evidence"))
    a,b,image,common=v.common_evidence()
    req(limit==p2.region_limit(len(image)),"physical budget changed")
    expected,details=p2.reexport(a,b,p2.APP,image,p2.TAG,limit)
    loader=p2.check_package(blob,expected,image,limit)
    req(details==p["independent_reconstruction"],"P2 reconstruction changed")
    negatives=p2.negative_tests(blob,image,limit)
    # Preserve the original combined gate's two ELF mutation controls.
    section=".external_app_"+p2.APP
    base,raw,idx=b.sec(section)
    matches=[(addr,s) for addr,t,s in b.rel(section) if t==2 and s[4]==idx]
    req(matches,"no local ABS32 for negative fixture")
    addr,_=matches[0]
    bad=copy.copy(b); data=bytearray(b.b)
    struct.pack_into("<I",data,b.sh[idx][4]+addr-base,0)
    bad.b=bytes(data)
    def reject(candidate,reason):
        try:
            p2.reexport(a,candidate,p2.APP,image,p2.TAG,limit)
        except ValueError as exc:
            req(reason in str(exc),"wrong negative failure: "+str(exc))
        else:
            raise ValueError("negative ELF accepted")
    reject(bad,"local ABS32 outside image")
    ri=b.idx[".rel"+section]
    data=bytearray(b.b)
    off=b.sh[ri][4]+4
    old=struct.unpack_from("<I",data,off)[0]
    struct.pack_into("<I",data,off,(old&~255)|255)
    bad=copy.copy(b);bad.b=bytes(data)
    reject(bad,"unsupported relocation")
    report=dict(common,status="PRO_P3_STATIC_PASS",combined=details,loader=loader,
                negative_fixtures=negatives+2,stock_firmware="PASS",
                root_object="PASS",hardware="NOT_TESTED",release_allowed=False,
                scope="Pro development static candidate; not hardware-qualified")
    (ev/"pro_p3_static.json").write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps(report,indent=2))
if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--limit",required=True,type=int)
    run(parser.parse_args().limit)
