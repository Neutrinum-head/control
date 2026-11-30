#!/usr/bin/env python3
"""Fail-closed pre-link M0 import inventory. Does not replace any post-link gate."""
import hashlib,json,os,pathlib,re,shlex,subprocess,sys
BAD="_ZN8baseband16is_image_runningEv"
RUN="_ZN8baseband9run_imageEN9portapack9spi_flash11image_tag_tEb"
STOP="_ZN8baseband8shutdownEv"
REF_SHA="240e6a878373fa6b747864a62db08d1ea1e4ea0b89260faa9af25987ea4eeeab"
SUFFIX="/firmware/application/external/neptun_ui_lab/main.cpp"
def require(ok,msg):
    if not ok: raise ValueError(msg)
def sha(p): return hashlib.sha256(p.read_bytes()).hexdigest()
def command(root):
    db=json.loads((root/"build/compile_commands.json").read_text())
    rows=[x for x in db if x["file"].endswith(SUFFIX)]
    require(len(rows)==1,"expected one M0 candidate compile command")
    row=rows[0]
    args=row.get("arguments") or shlex.split(row["command"])
    require(args.count("-o")==1 and args.count("-c")==1,"unexpected compile command")
    require("-mcpu=cortex-m0" in args and "-DPRALINE" in args,"wrong target")
    require(not any(x=="-flto" or x.startswith("-flto=") for x in args),"LTO object cannot be audited by this mode")
    require(not any(x in args for x in ("-MD","-MMD","-MF","-MT","-MQ")),"dependency output flags require review")
    cwd=pathlib.Path(row["directory"])
    src=(cwd/pathlib.Path(row["file"])).resolve()
    require(str(src)=="/havoc"+SUFFIX,"unexpected candidate source path")
    ix=[i for i,x in enumerate(args) if not x.startswith("-") and (cwd/pathlib.Path(x)).resolve()==src]
    require(len(ix)==1,"source argument ambiguous")
    return row,args,cwd,src,ix[0]
def compile_probes():
    root=pathlib.Path("/havoc");out=pathlib.Path("/evidence")
    row,args,cwd,src,ix=command(root)
    old=pathlib.Path("/old/main.cpp")
    require(src.read_bytes()==pathlib.Path("/sdk/main.cpp").read_bytes(),"registered F1 source mismatch")
    require(b"baseband::is_image_running()" in old.read_bytes(),"negative control source missing call")
    rec={"row":row,"source_sha256":sha(src),"negative_source_sha256":sha(old),"commands":{}}
    for name,p in (("candidate",src),("prior_rejected",old)):
        a=list(args)
        a[ix]=str(p)
        a[a.index("-o")+1]=str(out/(name+".o"))
        rec["commands"][name]=a
        (out/"prebuild_commands.json").write_text(json.dumps(rec,indent=2)+"\n")
        subprocess.run(a,cwd=cwd,check=True)
def readelf(flag,p):
    return subprocess.check_output(["readelf",flag,str(p)],text=True,env=dict(os.environ,LC_ALL="C"))
def imports(p):
    hdr=readelf("-h",p)
    require(all(re.search(x,hdr) for x in (r"Class:\s+ELF32",r"Data:.*little endian",r"Machine:\s+ARM",r"Type:\s+REL")),"not ARM ELF32 relocatable")
    require(".gnu.lto_" not in readelf("-SW",p),"unexpected LTO sections")
    out=set()
    for line in readelf("-sW",p).splitlines():
        f=line.split()
        if len(f)>=8 and f[0].endswith(":") and f[6]=="UND":
            require(len(f)==8,"unexpected undefined symbol format")
            out.add(f[7])
    require(out,"empty import inventory")
    return out
def baseline(p):
    sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"p04"))
    from compare_main_elf import load
    require(sha(p)==REF_SHA,"wrong P01 ELF hash")
    _,syms=load("readelf",p)
    names=set(syms)
    require(RUN in names and STOP in names and BAD not in names,"P01 known import invariant")
    return names
def audit():
    ev=pathlib.Path("evidence/import_audit")
    ref=pathlib.Path("reference/mayhem/build/firmware/application/application.elf")
    allowed=baseline(ref)
    old=imports(ev/"prior_rejected.o")
    new=imports(ev/"candidate.o")
    missing_old=sorted(old-allowed);missing_new=sorted(new-allowed)
    rec={"status":"REJECTED","reference_sha256":sha(ref),"baseline_names":len(allowed),
         "candidate_imports":sorted(new),"candidate_missing":missing_new,
         "prior_imports":sorted(old),"prior_missing":missing_old,
         "negative_control":BAD in missing_old,
         "scope":"undefined symbol names in exact non-LTO candidate object; no address or post-link equivalence proof"}
    if BAD in missing_old and BAD not in new and not missing_new and RUN in new and STOP in new:
        rec["status"]="PREBUILD_IMPORT_PASS"
    (ev/"prebuild_report.json").write_text(json.dumps(rec,indent=2)+"\n")
    print(json.dumps(rec,indent=2))
    require(rec["status"]=="PREBUILD_IMPORT_PASS","pre-build import audit failed; no waiver")
def verify():
    ev=pathlib.Path("evidence/import_audit")
    rec=json.loads((ev/"prebuild_commands.json").read_text())
    row,args,cwd,src,_=command(pathlib.Path("mayhem"))
    require(row==rec["row"],"compile command changed after preflight")
    def host_path(p):
        return pathlib.Path("mayhem")/p.relative_to("/havoc")
    require(sha(host_path(src))==rec["source_sha256"],"compiled source changed")
    obj=host_path(cwd/pathlib.Path(args[args.index("-o")+1]))
    report=json.loads((ev/"prebuild_report.json").read_text())
    require(report["status"]=="PREBUILD_IMPORT_PASS" and imports(obj)==set(report["candidate_imports"]),"actual built object differs from preflight import list")
    print("PREBUILD_IMPORT_RECHECK_PASS")
if __name__=="__main__":
    require(len(sys.argv)==2 and sys.argv[1] in ("compile","audit","verify"),"expected compile/audit/verify")
    {"compile":compile_probes,"audit":audit,"verify":verify}[sys.argv[1]]()
