#!/usr/bin/env python3
"""Compile exact registered TU; independently reject imports and escaped sections."""
import hashlib,json,pathlib,re,shlex,subprocess,sys
from pathlib import Path
def compile_root():
    root=Path("/havoc")
    rows=json.loads((root/"build/compile_commands.json").read_text())
    # Scope proof: size optimization must not leak into stock M4 modes.
    def effective_opt(suffix):
        matches=[r for r in rows if r["file"].endswith(suffix)]
        assert len(matches)==1,suffix
        argv=matches[0].get("arguments") or shlex.split(matches[0]["command"])
        flags=[x for x in argv if x in ("-O","-O0","-O1","-O2","-O3","-Os","-Og","-Ofast")]
        assert flags,suffix
        return flags[-1]
    scope={"NIN1":effective_opt("/baseband/proc_neptun_indicator.cpp"),
           "PSAN":effective_opt("/baseband/proc_spec_an.cpp")}
    assert scope=={"NIN1":"-Os","PSAN":"-O3"},scope
    Path("/evidence/m4_optimization_scope.json").write_text(json.dumps(scope,indent=2)+"\n")
    print("A08_M4_OPTIMIZATION_SCOPE_PASS",scope)
    matches=[r for r in rows if r["file"].endswith("/external/neptun_indicator/main.cpp")]
    assert len(matches)==1
    row=matches[0]
    args=row.get("arguments") or shlex.split(row["command"])
    assert args.count("-o")==1 and args.count("-c")==1
    assert "-mcpu=cortex-m0" in args and "-DPRALINE" in args
    assert all(args.count(f)==1 for f in ("-fno-ipa-cp","-fno-ipa-sra","-fno-partial-inlining"))
    assert not any(a=="-flto" or a.startswith("-flto=") for a in args)
    args[args.index("-o")+1]="/evidence/registered_root.o"
    args+=["-fstack-usage"]
    Path("/evidence/root_registered_command.json").write_text(json.dumps({"reference":row,"command":args},indent=2))
    subprocess.run(args,cwd=row["directory"],check=True)
    obj=Path("/evidence/registered_root.o")
    ranked=subprocess.check_output(["arm-none-eabi-nm","-S","--size-sort","--radix=d","-C",str(obj)],text=True)
    Path("/evidence/root_ranked_symbols.txt").write_text(ranked)
    print("A08 M0 registered-root largest symbols (decimal bytes):")
    print("\n".join(ranked.splitlines()[-60:]))
    dump=subprocess.check_output(["arm-none-eabi-objdump","-r",str(obj)],text=True)
    Path("/evidence/root_registered_relocations.txt").write_text(dump)
    audit_unreferenced(obj,dump)
    current=""
    for line in dump.splitlines():
        if line.startswith("RELOCATION RECORDS FOR"):current=line
        if ".rodata" in line and not line.startswith("RELOCATION RECORDS FOR"):print(current,line)
    sections=subprocess.check_output(["arm-none-eabi-size","-A",str(obj)],text=True)
    if any(line.split()[:1]==[".rodata"] for line in sections.splitlines()):
        data=subprocess.check_output(["arm-none-eabi-objdump","-s","-j",".rodata",str(obj)],text=True)
        Path("/evidence/root_anonymous_rodata.txt").write_text(data)
        print(data)
def audit_unreferenced(obj,dump):
    # Evidence only: zero inbound relocations is not proof of dead code.
    # Externally visible entry points, aliases, linker roots and callbacks
    # may be reached outside this translation unit.
    table=subprocess.check_output(["arm-none-eabi-objdump","-t",str(obj)],text=True)
    sizes=subprocess.check_output(["arm-none-eabi-size","-A",str(obj)],text=True)
    Path("/evidence/root_symbol_table.txt").write_text(table)
    Path("/evidence/root_section_sizes.txt").write_text(sizes)
    sections={}
    for line in sizes.splitlines():
        f=line.split()
        if len(f)>=3 and f[0].startswith(".") and f[1].isdigit():
            sections[f[0]]=int(f[1])
    symbols={}
    for line in table.splitlines():
        f=line.split()
        if len(f)>=4 and re.fullmatch(r"[0-9a-fA-F]+",f[0]) and f[-3] in sections:
            symbols.setdefault(f[-1],set()).add(f[-3])
    inbound={s:set() for s in sections}
    current=None
    for line in dump.splitlines():
        m=re.match(r"RELOCATION RECORDS FOR \\[(.*)\\]:",line)
        if m:
            current=m.group(1)
            continue
        if not current or current.startswith((".debug",".comment",".ARM.attributes")):
            continue
        f=line.split()
        if len(f)<3 or not f[1].startswith("R_ARM_"):
            continue
        target=re.sub(r"[+-]0x[0-9a-fA-F]+$","",f[2])
        destinations=symbols.get(target,set()) | ({target} if target in sections else set())
        for dest in destinations:
            if dest!=current:
                inbound[dest].add(current)
    candidates=[{"section":s,"bytes":n} for s,n in sections.items()
                if s.startswith(".text.") and "neptun_indicator" in s and n and not inbound[s]]
    candidates.sort(key=lambda x:(-x["bytes"],x["section"]))
    report={"scope":"registered object only; candidates, not proven dead or linked savings",
            "candidates":candidates,"candidate_bytes":sum(x["bytes"] for x in candidates)}
    Path("/evidence/root_unreferenced_candidates.json").write_text(json.dumps(report,indent=2)+"\n")
    print("A08_M0_ZERO_INBOUND_CANDIDATES",json.dumps(report))
def audit():
    sdk=Path(__file__).resolve().parents[2]
    sys.path.insert(0,str(sdk/"p06e4c2_f1"))
    import prebuild_import_audit as ia
    sys.path.insert(0,str(sdk/"p06e4c2_f3"))
    import section_audit as sa
    import re
    ref=Path("reference/mayhem/build/firmware/application/application.elf")
    f1=sa.inspect(Path("f1_reference/import_audit/candidate.o"))
    f2=sa.inspect(Path("f2_reference/import_audit/candidate.o"))
    assert f1["sha256"]==sa.F1_SHA and f2["sha256"]==sa.F2_SHA
    assert len(f1["outside"])==14
    assert sa.diff(f1["outside"],f2["outside"])=={k:"new" for k in sa.LEAKS}
    obj=Path("evidence/registered_root.o")
    inspected=sa.inspect(obj)
    all_sections={**inspected["outside"],**inspected["inside"]}
    inside={k:v for k,v in all_sections.items() if k==".external_app.app_neptun_indicator.application_information" or re.search("ui.*external_app.*neptun_indicator",k)}
    outside={k:v for k,v in all_sections.items() if k not in inside}
    missing=sorted(ia.imports(obj)-ia.baseline(ref))
    escaped=sa.diff(f1["outside"],outside)
    raw=sum(x["size"] for x in inside.values())
    report={"status":"PRELINK_PASS" if not missing and not escaped else "REJECTED","object_sha256":hashlib.sha256(obj.read_bytes()).hexdigest(),"missing_imports":missing,"escaped_sections":escaped,"outside":outside,"raw_target_bytes":raw,"nominal_reserve":32768-raw,"scope":"registered combined controller root; no final link or hardware proof"}
    Path("evidence/root_preflight.json").write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps(report,indent=2))
    assert report["status"]=="PRELINK_PASS","root prelink rejected; no waiver"
if __name__=="__main__":
    assert len(sys.argv)==2 and sys.argv[1] in ("compile","audit")
    (compile_root if sys.argv[1]=="compile" else audit)()
