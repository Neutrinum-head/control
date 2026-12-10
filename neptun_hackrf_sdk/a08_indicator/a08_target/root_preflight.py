#!/usr/bin/env python3
"""Compile exact registered TU; independently reject imports and escaped sections."""
import hashlib,json,os,pathlib,re,shlex,subprocess,sys
from pathlib import Path

def choose_m0(root,rows,row,args):
    """Compare the identical TU under bounded, source-local size options."""
    sys.path.insert(0,"/sdk/p06e4c2_f3")
    import section_audit as sa
    ev=Path("/evidence")
    def inventory(obj):
        info=sa.inspect(obj)
        all_sections={**info["inside"],**info["outside"]}
        inside={k:v for k,v in all_sections.items() if k==".external_app.app_neptun_indicator.application_information" or re.search("ui.*external_app.*neptun_indicator",k)}
        outside={k:v for k,v in all_sections.items() if k not in inside}
        imports=set(subprocess.check_output(["arm-none-eabi-nm","-u",str(obj)],text=True).splitlines())
        raw=sum(v["size"] for v in inside.values())
        bound=sum(v["size"]+max(v["align"]-1,0) for v in inside.values())
        return inside,outside,imports,raw,bound
    variants=[(),("-fno-inline-functions",),("-fno-inline-small-functions",),
        ("-fno-inline-functions","-fno-inline-small-functions"),
        ("-fno-inline-functions","-fno-inline-small-functions","-fno-inline-functions-called-once"),
        # SPECTRUM F10b..g measured no-dom and scoped alignment candidates.
        # They are independent trials here, not inherited winning flags.
        ("-fno-tree-dominator-opts",),("-fno-tree-sra",),
        ("-fno-tree-pre",),("-fno-reorder-blocks",),("-fno-tree-tail-merge",),
        ("-falign-functions=2",),("-fno-tree-dominator-opts","-falign-functions=2"),
        # Exact wide text division is a source-local candidate. Baseline
        # retains the old implementation; accept only an eligible size win.
        ("-DNEPTUN_A09_COMPACT_TEXT=1",),
        ("-DNEPTUN_A09_COMPACT_TEXT=1","-fno-tree-dominator-opts")]
    reports=[];best=None;baseline=None
    for i,flags in enumerate(variants):
        obj=ev/("m0_size_trial_%d.o"%i)
        cmd=list(args);cmd[cmd.index("-o")+1]=str(obj);cmd+=list(flags)
        result=subprocess.run(cmd,cwd=row["directory"],stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True)
        (ev/("m0_size_trial_%d.log"%i)).write_text(result.stdout)
        rec={"flags":flags,"command":cmd,"returncode":result.returncode}
        reports.append(rec)
        if result.returncode:
            if i==0: raise RuntimeError("baseline M0 compilation failed: "+result.stdout[-4000:])
            rec["eligible"]=False
            continue
        inv=inventory(obj)
        if i==0: baseline=inv
        assert baseline is not None
        rec.update(object_sha256=hashlib.sha256(obj.read_bytes()).hexdigest(),
                   raw=inv[3],alignment_upper_bound=inv[4],
                   outside_changed=sorted(k for k in set(inv[1])|set(baseline[1]) if inv[1].get(k)!=baseline[1].get(k)),
                   added_imports=sorted(inv[2]-baseline[2]))
        rec["eligible"]=not rec["outside_changed"] and not rec["added_imports"]
        if i and (inv[3]>=baseline[3] or inv[4]>=baseline[4]):rec["eligible"]=False
        if rec["eligible"] and (best is None or (inv[4],inv[3])<(best[0][4],best[0][3])):
            best=(inv,flags)
        print("A08_M0_SIZE_TRIAL",json.dumps({k:v for k,v in rec.items() if k!="command"}))
    assert best is not None
    selected,flags=best
    if flags:
        p=root/"firmware/application/external/external.cmake"
        old=p.read_text()
        anchor='COMPILE_OPTIONS "-fno-ipa-cp;-fno-ipa-sra;-fno-partial-inlining;-I/core_pin"'
        assert old.count(anchor)==1
        p.write_text(old.replace(anchor,anchor[:-1]+";"+";".join(flags)+'"'))
        subprocess.run(["cmake","-S",".","-B","build","-DBOARD=PRALINE","-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"],cwd=root,check=True)
        updated=json.loads((root/"build/compile_commands.json").read_text())
        def others(db):return sorted(json.dumps(x,sort_keys=True) for x in db if not x["file"].endswith("/external/neptun_indicator/main.cpp"))
        assert others(rows)==others(updated),"non-target compiler command changed"
        matches=[x for x in updated if x["file"].endswith("/external/neptun_indicator/main.cpp")]
        assert len(matches)==1
        new=matches[0]
        new_args=new.get("arguments") or shlex.split(new["command"])
        # CMake may place source-local options anywhere in the command.
        stripped=[x for x in new_args if x not in flags]
        assert stripped==args and all(new_args.count(f)==1 for f in flags),"unexpected M0 command change"
        row,args=new,new_args
    chosen=next(r for r in reports if tuple(r["flags"])==flags)
    assert chosen["eligible"]
    (ev/"m0_size_trials.json").write_text(json.dumps({"trials":reports,"selected_flags":flags,
        "selected_trial_sha256":chosen["object_sha256"],"raw":selected[3],
        "alignment_upper_bound":selected[4],
        "scope":"object footprint heuristic; registered and linked object gates remain mandatory"},indent=2)+"\n")
    print("A08_M0_SIZE_SELECTED",json.dumps({"flags":flags,"raw":selected[3],"alignment_upper_bound":selected[4]}))
    return row,args,selected,inventory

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
    nin=[r for r in rows if r["file"].endswith("/baseband/proc_neptun_indicator.cpp")]
    assert len(nin)==1
    argv=nin[0].get("arguments") or shlex.split(nin[0]["command"])
    compact_flags=("-fno-ipa-cp","-fno-ipa-sra","-fno-partial-inlining")
    assert all(argv.count(flag)==1 for flag in compact_flags)
    psan=[r for r in rows if r["file"].endswith("/baseband/proc_spec_an.cpp")]
    assert len(psan)==1
    psan_args=psan[0].get("arguments") or shlex.split(psan[0]["command"])
    assert not any(flag in psan_args for flag in compact_flags)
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
    selected=inventory=None
    if os.environ.get("NEPTUN_M0_SIZE_SWEEP")=="1":
        row,args,selected,inventory=choose_m0(root,rows,row,args)
    else:
        print("A08_M0_SIZE_SWEEP_SKIPPED: F17-F2/F3 measured baseline; explicit opt-in available")
    args=list(args)
    args[args.index("-o")+1]="/evidence/registered_root.o"
    args+=["-fstack-usage"]
    Path("/evidence/root_registered_command.json").write_text(json.dumps({"reference":row,"command":args},indent=2))
    subprocess.run(args,cwd=row["directory"],check=True)
    obj=Path("/evidence/registered_root.o")
    if inventory is not None:
        assert inventory(obj)==selected,"registered M0 differs from measured trial"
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
        prefix="RELOCATION RECORDS FOR ["
        if line.startswith(prefix) and line.endswith("]:"):
            current=line[len(prefix):-2]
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
    edges=sum(len(v) for v in inbound.values())
    live={k:any(v for s,v in inbound.items() if s.endswith(k)) for k in ("6sampleEv","10start_liveEv")}
    valid=edges>0 and all(live.values())
    candidates=[{"section":s,"bytes":n} for s,n in sections.items()
                if s.startswith(".text.") and "neptun_indicator" in s and n and not inbound[s]]
    candidates.sort(key=lambda x:(-x["bytes"],x["section"]))
    report={"scope":"registered object only; candidates, not proven dead or linked savings",
            "status":"CANDIDATES_ONLY" if valid else "INVALID_GRAPH",
            "resolved_edges":edges,"known_live":live,
            "candidates":candidates if valid else [],
            "candidate_bytes":sum(x["bytes"] for x in candidates) if valid else None}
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
