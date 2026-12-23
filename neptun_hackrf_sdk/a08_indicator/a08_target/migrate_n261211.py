#!/usr/bin/env python3
"""Reuse HUNTER's verified stock reference and existing INFRA01. Stage
only named SDK-dependent validation helpers in disposable CI workspace.
Protected legacy sources and rollback are immutable.
"""
import datetime, hashlib, json, pathlib, shutil, struct, subprocess, sys
P=pathlib.Path
SDK=P("neptun_hackrf_sdk")
W=P("migration_sdk")
R=P("reference")
F=R/"mayhem/build/firmware"
PIN="5a2d755e436bfb364c1058334e7387ba322cc96a"
SUB="3088846ec851347982610c6255da45f237a17b83"
ELF="504df8b8fe0fa18d6144abc65b177ca1af34e1b7797359b942e40bff3d2a3f98"
OLD_ELF="240e6a878373fa6b747864a62db08d1ea1e4ea0b89260faa9af25987ea4eeeab"
ABI="4cffc629dd3e4c3a8d621efd9c84f26eed9cc5a0a1a32e350076e8258c0ba9ff"
OLD_ABI="0e156abdae8afd3a89a64134aa8ac94851e4dcb69c63e4c31dd300b8e0e74db1"
NORMAL="d2f8296782e651a333da9358b533d1df3d453a01860250c2a66210b0e05bb1e8"
FILES={
 "application/application.elf":ELF,
 "application/application.map":"a2de1a262dd5ced3fde88bd17bbeba9fca4ac0d7445d9b1b21e6814b7788724d",
 "portapack-mayhem-firmware.bin":"48a5990a3572fb4c8fcb46e065102bcce2370d0139ce8f599aa529d98a41a9e6",
 "application/calculator.ppma":"ff9903c71e65feccb48e6c9168e50c55e6f00eaa422a528a48ea9e3bae30e106",
 "application/font_viewer.ppma":"475ba1008fdf4b26161c1b2e24ee45e1ae876ffe46c9a07ed69d87cb98151b95",
 "application/mcu_temperature.ppma":"c282c0057834112343735eeb28a4b49634695683baff17a3b40bfb97b62ed767",
 "application/stopwatch.ppma":"c907f40fe640427cc193f2d9da3fcb3d4813c3dfdd420fe7caedbd70b33501b6",
 "application/spec_an.ppma":"b42c2c4850f7aa2b8225b7e17ac1d280afeee1fa7fe25b3713999c38f2872e14"}
DELTA={"id.SubGhzChatPacket":125,"id.HorusPacket":126,"id.HorusRxStatus":127,
       "id.WSPRPacket":128,"id.WSPRRxStatus":129,"id.WSPRRestart":132,"id.MAX":133}
def req(ok,msg):
    if not ok:raise ValueError(msg)
def sha(b):return hashlib.sha256(b).hexdigest()
def digest(p):return sha(p.read_bytes())
def manifest(d):return sha(json.dumps(d,sort_keys=True,separators=(",",":")).encode())
def unique(root,name):
    paths=list(root.rglob(name));req(len(paths)==1,"ambiguous "+name);return paths[0]
def patch(path,a,b,n=1):
    s=path.read_text()
    req(s.count(a)==n,"unexpected patch anchor "+str(path)+": "+a)
    path.write_text(s.replace(a,b))
def main():
    req(not sys.flags.optimize,"Python assertions mandatory")
    for path,commit in (("mayhem",PIN),("mayhem/hackrf",SUB)):
        req(subprocess.check_output(["git","-C",path,"rev-parse","HEAD"],text=True).strip()==commit,"SDK pin "+path)
    t=json.loads((R/"TARGET.json").read_text())
    req(all(t.get(k)==v for k,v in {"sdk":"n_261211","commit":PIN,"hackrf":SUB,"board":"PRALINE","gcc":"9.2.1","version_md5":"0xf30eccf7","official_run":48678907584,"official_artifact":16471324328,"official_bin_sha256":"02a9f38cedcea11d699525880f445c6f709d554cc16f9a8116573bf95e9f7abc","expected_normalized_sha256":NORMAL,"actual_normalized_sha256":NORMAL,"abi_entries":393,"abi_manifest_sha256":ABI,"legacy_abi_delta":DELTA,"stock_files":FILES}.items()),"reference metadata")
    for n,h in FILES.items():req(digest(F/n)==h,"reference file "+n)
    b=(F/"portapack-mayhem-firmware.bin").read_bytes()
    req(len(b)==4194304 and sum(x[0] for x in struct.iter_unpack("<I",b))&0xffffffff==0,"stock checksum")
    m=bytearray(b)
    for o,n,fmt in ((0xbbb0f,11,"%b %d %Y"),(0xbbb36,8,"%H:%M:%S")):
        req(b[o+n]==0,"stock stamp terminator")
        datetime.datetime.strptime(b[o:o+n].decode("ascii"),fmt);m[o:o+n]=bytes(n)
    m[-4:]=bytes(4);req(sha(m)==NORMAL,"official normalized firmware mismatch")
    for name in FILES:
        if name.endswith(".ppma"):
            a=(F/name).read_bytes()
            req(len(a)%4==0 and len(a)<=65536 and struct.unpack_from("<II",a,8)==(3,0xf30eccf7) and sum(x[0] for x in struct.iter_unpack("<I",a))&0xffffffff==0,"stock PPMA "+name)
    sys.path.insert(0,str((SDK/"p06e4c1").resolve()))
    import validate_combined as old
    legacy=P("abi_reference_old")
    req(old.abi_evidence(legacy)["manifest_sha256"]==OLD_ABI,"legacy ABI digest")
    fresh=R/"abi_reference"
    report=json.loads((fresh/"E4B_report.json").read_text())
    req(report["status"]=="E4B_ABI_BASELINE_PASS" and report["fields_compared"]==393 and report["negative_fixtures"]==12 and report["shared_size"]==6728 and report["shared_alignment"]==8,"new ABI report")
    for core in ("m0","m4"):
        a=json.loads(unique(legacy,"abi_"+core+".json").read_text())
        d=json.loads((fresh/("abi_"+core+".json")).read_text())
        raw=(fresh/("abi_"+core+".bin")).read_bytes()
        o=old.arm.ELF(fresh/("abi_"+core+".o"))
        expected=dict(a);expected.update(DELTA)
        req(len(a)==387 and len(d)==393 and d==expected and manifest(d)==ABI,"unexpected ABI delta "+core)
        req(len(raw)==393*4 and tuple(d.values())==struct.unpack("<"+"I"*393,raw) and o.sec(".neptun_abi")[1]==raw,"ABI binary/object "+core)
    req(not W.exists() and not P("abi_reference").exists(),"migration workspace already exists")
    for d,names in {"p04":("audit_veneer.py","compare_main_elf.py","validate_m0.py"),"p05":("firmware_qa.py",),"p06e4a":("validate_m4_baseline.py",),"p06e4b":("abi_probe.py",),"p06e4c1":("validate_combined.py",),"p06e4c2_f1":("prebuild_import_audit.py",)}.items():
        (W/d).mkdir(parents=True)
        for n in names:shutil.copy2(SDK/d/n,W/d/n)
    patch(W/"p06e4b/abi_probe.py",'"id.MAX":125','"id.MAX":133')
    patch(W/"p06e4c1/validate_combined.py","387","393",3)
    patch(W/"p06e4a/validate_m4_baseline.py","version==0x1021a7a0","version==0xf30eccf7")
    patch(W/"p04/validate_m0.py","0x1021a7a0","0xf30eccf7")
    for name in ("p04/validate_m0.py","p05/firmware_qa.py"):
        patch(W/name,"0xbdb83","0xbbb0f");patch(W/name,"0xbdbaa","0xbbb36")
    for name in ("p04/validate_m0.py","p06e4c2_f1/prebuild_import_audit.py"):
        patch(W/name,OLD_ELF,ELF)
    shutil.copytree(fresh,"abi_reference")
    out=dict(t,status="NEPTUN_N261211_REFERENCE_BIND_PASS",reference_run=48821879707,reference_artifact=16544292155,
             validators={str(p.relative_to(W)):digest(p) for p in W.rglob("*.py")},
             candidate_commit=subprocess.check_output(["git","rev-parse","HEAD"],text=True).strip())
    P("evidence/SDK_MIGRATION_REFERENCE.json").write_text(json.dumps(out,indent=2)+"\n")
    print("NEPTUN_N261211_REFERENCE_BIND_PASS 393 ABI fields; 12 negative fixtures retained")
if __name__=="__main__":main()
