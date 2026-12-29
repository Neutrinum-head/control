#!/usr/bin/env python3
"""Compile exact registered TU; independently reject imports and escaped sections."""
import hashlib,json,os,pathlib,re,shlex,struct,subprocess,sys
from pathlib import Path

def section_bytes(path,name):
    # Exact little-endian ELF32 section bytes, not the symbol-size heuristic.
    data=path.read_bytes()
    assert data[:6]==b"\x7fELF\x01\x01"
    off=struct.unpack_from("<I",data,32)[0]
    entsize,count,strings=struct.unpack_from("<HHH",data,46)
    assert entsize==40 and 0<strings<count
    headers=[struct.unpack_from("<10I",data,off+i*entsize) for i in range(count)]
    sh=headers[strings]
    names=data[sh[4]:sh[4]+sh[5]]
    hits=[h for h in headers if names[h[0]:].split(b"\0",1)[0].decode()==name]
    assert len(hits)==1,name
    h=hits[0]
    return data[h[4]:h[4]+h[5]]

def verify_sparse_entry(baseline,candidate):
    prefix=".rodata.ui.external_app.neptun_indicator."
    original=section_bytes(baseline,prefix+"default_entry")
    words=section_bytes(candidate,prefix+"sparse_entry_words")
    pairs=section_bytes(candidate,prefix+"sparse_entry_pairs")
    role=os.environ.get("NEPTUN_BUILD_ROLE")
    assert role in ("indicator","rf_cal"), "explicit native role required for sparse entry proof"
    expected_size=296 if role=="rf_cal" else 288
    assert len(original)==expected_size and len(words)==72 and len(pairs)==60
    decoded=bytearray(len(original))
    previous=-1
    for i,w in zip(pairs[::2],pairs[1::2]):
        assert previous<i<len(original)//4 and w<len(words)//4
        decoded[4*i:4*i+4]=words[4*w:4*w+4]
        previous=i
    assert decoded==original,"sparse defaults differ from independently compiled target"
    print("A09_SPARSE_ENTRY_ARM_BYTES_PASS",hashlib.sha256(original).hexdigest())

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
        ("-DNEPTUN_A09_COMPACT_TEXT=1","-fno-tree-dominator-opts"),
        ("-DNEPTUN_A09_CHECKED_IPC=1","-fno-tree-dominator-opts"),
        ("-DNEPTUN_A09_SPARSE_ENTRY=1","-fno-tree-dominator-opts"),
        ("-DNEPTUN_A09_DIRECT_ENTRY=1","-fno-tree-dominator-opts"),
        ("-DNEPTUN_A09_SPARSE_ENTRY=1","-DNEPTUN_A09_CHECKED_IPC=1","-fno-tree-dominator-opts"),
        ("-DNEPTUN_A09_ZERO_DECODE=1","-fno-tree-dominator-opts"),
        ("-DNEPTUN_A09_SELECTIVE_IPA=1","-fno-tree-dominator-opts"),
        ("-DNEPTUN_A09_SPARSE_ENTRY=1","-DNEPTUN_A09_SELECTIVE_IPA=1","-fno-tree-dominator-opts"),
        ("-DNEPTUN_A09_DIRECT_ENTRY=1","-DNEPTUN_A09_SELECTIVE_IPA=1","-fno-tree-dominator-opts")]
    # #641 linked M0 winner. The prior independent trials did not combine
    # sparse defaults + no-dom with these additional local passes.
    # Keep the default object for placement/import and sparse-byte proofs.
    prior=("-DNEPTUN_A09_SPARSE_ENTRY=1","-fno-tree-dominator-opts")
    assert prior in variants
    fresh=[prior+extra for extra in (
        ("-fno-inline-functions-called-once",),
        ("-fno-inline-small-functions",),
        ("-fno-tree-sra",),
        ("-fno-tree-pre",),
        ("-fno-reorder-blocks",),
        ("-fno-tree-tail-merge",),
        ("-falign-functions=2",))]
    assert not any(flags in variants for flags in fresh)
    focused=os.environ.get("NEPTUN_A09_FOCUSED")=="1"
    compact=prior+("-fipa-sra","-fipa-cp")
    if os.environ.get("NEPTUN_BUILD_ROLE")=="indicator" and os.environ.get("NEPTUN_G06B_BENCH")=="1": compact+=("-finline-limit=512",)
    if focused:
        # ZERO UI cold-path alternatives; scope and actual independent
        # link gates decide. No new compiler option on RF-CAL.
        cold=[compact+("-DNEPTUN_ZERO_UI_COLD=1",),
              compact+("-DNEPTUN_ZERO_UI_COLD=2",),
              compact+("-DNEPTUN_ZERO_UI_COLD=1","-falign-functions=2"),
              compact+("-fno-reorder-blocks","-falign-functions=2")]
        variants=[(),prior] if os.environ.get("NEPTUN_BUILD_ROLE")=="rf_cal" else [(),prior,compact]+cold
        if os.environ.get("NEPTUN_BUILD_ROLE")=="indicator":
            variants.extend(compact+("-DNEPTUN_D16_LOCAL="+str(i),) for i in range(1,16))
    else:
        variants+=fresh
        if os.environ.get("NEPTUN_BUILD_ROLE")!="rf_cal": variants.append(compact)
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
        if "-DNEPTUN_A09_SPARSE_ENTRY=1" in flags:
            verify_sparse_entry(ev/"m0_size_trial_0.o",obj)
        rec["scope_eligible"]=not rec["outside_changed"] and not rec["added_imports"]
        rec["eligible"]=rec["scope_eligible"]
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
    (ev/"m0_size_trials.json").write_text(json.dumps({"trials":reports,"focused":focused,"selected_flags":flags,
        "selected_trial_sha256":chosen["object_sha256"],"raw":selected[3],
        "alignment_upper_bound":selected[4],
        "scope":"object footprint heuristic; registered and linked object gates remain mandatory"},indent=2)+"\n")
    print("A08_M0_SIZE_SELECTED",json.dumps({"flags":flags,"raw":selected[3],"alignment_upper_bound":selected[4]}))
    return row,args,selected,inventory

def select_linked():
    """Bounded diagnostic relinks under the exact physical limit.
    Preserve stock linker source and all other compile commands. The
    winner still must pass the independent root, P1/P2/P3 and stock tests.
    """
    root=Path("/havoc")
    ev=Path("/evidence")
    path=ev/"m0_size_trials.json"
    trial=json.loads(path.read_text())
    budget=json.loads((ev/"pro_p0_budget.json").read_text())
    image=(root/"build/firmware/baseband/NIN1.bin").read_bytes()
    assert budget["status"]=="PRO_P0_BUDGET_MEASURED"
    assert len(image)==budget["m4_image_bytes"] and hashlib.sha256(image).hexdigest()==budget["m4_sha256"]
    reserve=int(os.environ.get("NEPTUN_ZERO6_BENCH_RESERVE","2048"))
    assert reserve in (2048,1164,1104,740,724,716,468,320,248,204,24) and reserve==budget["target_shared_reserve_bytes"]
    if reserve==24:
        assert os.environ.get("NEPTUN_BUILD_ROLE")=="indicator" and os.environ.get("NEPTUN_G10_BENCH")=="1"
        assert all(os.environ.get("NEPTUN_"+v+"_BENCH")!="1" for v in ("G01","G08","G09"))
    else:
        assert os.environ.get("NEPTUN_G10_BENCH")!="1"
    if reserve==204:
        assert os.environ.get("NEPTUN_BUILD_ROLE")=="indicator" and os.environ.get("NEPTUN_G09_BENCH")=="1" and os.environ.get("NEPTUN_G08_BENCH")!="1"
    if reserve==248:
        assert os.environ.get("NEPTUN_BUILD_ROLE")=="indicator" and os.environ.get("NEPTUN_G08_BENCH")=="1"
    if reserve==320:
        assert os.environ.get("NEPTUN_BUILD_ROLE")=="indicator" and os.environ.get("NEPTUN_G01_BENCH")=="1"
    limit=65536-len(image)-4-reserve
    assert limit==budget["max_m0_with_reserve_bytes"]
    if limit<=32768:
        print("A09_LINK_SELECTION_NOT_APPLICABLE")
        return
    assert 32768<limit<65536 and limit%4==0
    cm=root/"firmware/application/external/external.cmake"
    db=root/"build/compile_commands.json"
    ld=root/"build/firmware/application/external/external.ld"
    appdir=root/"build/firmware/application"
    elf=appdir/"application.elf"
    mapfile=appdir/"application.map"
    assert not elf.exists()
    stock_ld=ld.read_text()
    original=cm.read_text()
    first=tuple(trial["selected_flags"])
    fixed="-fno-ipa-cp;-fno-ipa-sra;-fno-partial-inlining;-I/core_pin"
    def property_line(flags):
        return 'set_source_files_properties(external/neptun_indicator/main.cpp PROPERTIES COMPILE_OPTIONS "'+fixed+(";"+";".join(flags) if flags else "")+'")'
    anchor=property_line(first)
    assert original.count(anchor)==1
    baseline=json.loads(db.read_text())
    def target(row):
        return row["file"].endswith("/external/neptun_indicator/main.cpp")
    def args(row):
        return row.get("arguments") or shlex.split(row["command"])
    def others(rows):
        return sorted(json.dumps(r,sort_keys=True) for r in rows if not target(r))
    def target_args(rows):
        hits=[r for r in rows if target(r)]
        assert len(hits)==1
        return args(hits[0])
    initial_args=target_args(baseline)
    assert all(initial_args.count(x)==1 for x in first)
    unselected=[x for x in initial_args if x not in first]
    def configure(flags):
        wanted=original.replace(anchor,property_line(flags))
        if cm.read_text()!=wanted:
            cm.write_text(wanted)
            subprocess.run(["cmake","-S",".","-B","build","-DBOARD=PRALINE","-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"],cwd=root,check=True,stdout=subprocess.DEVNULL)
        actual=json.loads(db.read_text())
        assert others(actual)==others(baseline),"non-target compile command changed"
        a=target_args(actual)
        assert [x for x in a if x not in flags]==unselected and all(a.count(x)==1 for x in flags)
        assert ld.read_text()==stock_ld,"stock linker changed on configure"
    pattern=re.compile(r"^(\s*ram_external_app_\w+\s+\(rwx\)\s*:\s*org\s*=\s*)(0x[0-9A-Fa-f]+)(,\s*len\s*=\s*)(\d+)k\s*$",re.M)
    regions=list(pattern.finditer(stock_ld))
    hits=[m for m in regions if re.search(r"\bram_external_app_neptun_indicator\b",m[1])]
    assert len(hits)==1 and int(hits[0][4])==32
    m=hits[0]
    vma=int(m[2],16)
    assert all(vma+limit<int(x[2],16) or int(x[2],16)+int(x[4])*1024<=vma for x in regions if x is not m)
    bounded=stock_ld[:m.start(4)]+str(limit)+stock_ld[m.end(4)+1:]
    # One representative per structural family, including the previous
    # #623 IPC route, #625 checked route, and both default initializers.
    # Keep scope gates; do not exclude a candidate merely on raw bytes.
    groups={}
    for rec in trial["trials"]:
        if not rec.get("scope_eligible"):
            continue
        flags=tuple(rec["flags"])
        family=tuple(x for x in flags if x.startswith("-DNEPTUN_A09_") and "COMPACT_TEXT" not in x)
        if family not in groups or (rec["alignment_upper_bound"],rec["raw"])<(groups[family]["alignment_upper_bound"],groups[family]["raw"]):
            groups[family]=rec
    assert () in groups
    candidates=[groups[()]]
    for family,rec in sorted(groups.items(),key=lambda x:(x[1]["alignment_upper_bound"],x[1]["raw"])):
        if family and len(candidates)<4:
            candidates.append(rec)
    # Also include the measured raw winner if it was not already included.
    selected=next(r for r in trial["trials"] if tuple(r["flags"])==first)
    if selected not in candidates:
        candidates.append(selected)
    if trial.get("focused"):
        prior=("-DNEPTUN_A09_SPARSE_ENTRY=1","-fno-tree-dominator-opts")
        # #643 proved no improvement over #641. Do not repeat the
        # same compiler/link trials while only the M4 source changes.
        compact=prior+("-fipa-sra","-fipa-cp")
        if os.environ.get("NEPTUN_BUILD_ROLE")=="indicator" and os.environ.get("NEPTUN_G06B_BENCH")=="1": compact+=("-finline-limit=512",)
        cold=[compact+("-DNEPTUN_ZERO_UI_COLD=1",),
              compact+("-DNEPTUN_ZERO_UI_COLD=2",),
              compact+("-DNEPTUN_ZERO_UI_COLD=1","-falign-functions=2"),
              compact+("-fno-reorder-blocks","-falign-functions=2")]
        expected=[(),prior] if os.environ.get("NEPTUN_BUILD_ROLE")=="rf_cal" else [(),prior,compact]+cold
        scoped=[compact+("-DNEPTUN_D16_LOCAL="+str(i),) for i in range(1,16)]
        if os.environ.get("NEPTUN_BUILD_ROLE")=="indicator":expected+=scoped
        assert [tuple(x["flags"]) for x in trial["trials"]]==expected
        candidates=[x for x in trial["trials"] if tuple(x["flags"]) in expected[1:] and x.get("scope_eligible")]
        assert any(tuple(x["flags"])==prior for x in candidates),"measured #641 baseline not reproducible"
        if reserve in (468,320,248,204,24):
            # Owner-approved scoped bench floors; G01 signed off 320 B.
            # Recheck the measured compact flags, then run P1/P2/P3.
            assert os.environ.get("NEPTUN_BUILD_ROLE")=="indicator"
            if reserve==24:
                # D16 measurement run 52629569275. Keep the same physical
                # ceiling, checksum and lab floor with the new exact image.
                assert len(image)==24332 and limit==41176
                assert hashlib.sha256(image).hexdigest()=="1cae0aedff8b70031537bc87b7f6b5705dc1469d329ab987cda976ae29cb0c1c"
            else:
                assert len(image)==24340 and limit=={468:40724,320:40872,248:40944,204:40988}[reserve]
            if reserve==24:
                # Only the smallest qualified controller-local option. Every
                # candidate must retain the stock symbol and section boundary.
                candidates=[x for x in candidates if tuple(x["flags"]) in scoped and x["eligible"]]
                candidates=sorted(candidates,key=lambda x:(x["alignment_upper_bound"],x["raw"]))[:1]
            else:
                candidates=[x for x in candidates if tuple(x["flags"])==compact]
            assert len(candidates)==1,"measured compact winner not eligible"
    results=[]
    result_path=ev/"m0_linked_trials.json"
    winner=None
    def save():
        result_path.write_text(json.dumps({"limit":limit,"m4_bytes":len(image),"trials":results,"selected":winner,
            "scope":"actual bounded diagnostic links; independent final qualification mandatory"},indent=2)+"\n")
    try:
        for i,rec in enumerate(candidates):
            flags=tuple(rec["flags"])
            configure(flags)
            assert not elf.exists()
            if mapfile.exists():mapfile.unlink()
            try:
                ld.write_text(bounded)
                assert ld.read_text()==bounded
                log=ev/("m0_linked_trial_%d.log"%i)
                with log.open("w") as f:
                    ret=subprocess.run(["cmake","--build","build","--target","application.elf","--","-j2"],cwd=root,stdout=f,stderr=subprocess.STDOUT)
                assert ld.read_text()==bounded,"diagnostic linker regenerated"
                assert mapfile.exists(),"missing fresh diagnostic map"
                raw=mapfile.read_text(errors="replace")
                (ev/("m0_linked_trial_%d.map"%i)).write_text(raw)
                sections=re.findall(r"^\.external_app_neptun_indicator\s*\n\s*(0x[0-9a-fA-F]+)\s+(0x[0-9a-fA-F]+)\s*$",raw,re.M)
                assert len(sections)==1 and int(sections[0][0],16)==vma
                n=int(sections[0][1],16)
                assert n>=84 and n%4==0
                if ret.returncode:
                    failure=log.read_text(errors="replace")
                    errors=re.findall(r"region .ram_external_app_neptun_indicator. overflowed by (\d+) bytes",failure)
                    assert not re.search(r"undefined reference|multiple definition|cannot find|internal compiler error|fatal error:|relocation truncated",failure,re.I),"unrelated link failure"
                    assert len(re.findall(r"overflowed by \d+ bytes",failure))==1
                    assert not elf.exists() and len(errors)==1 and n==limit+int(errors[0]) and n>limit,"non-budget link failure"
                else:
                    assert elf.exists() and n<=limit
                    assert len(section_bytes(elf,".external_app_neptun_indicator"))==n
                # Record linker-generated bytes, not just the input sections.
                chunk=raw
                # Map may also describe zero-sized or unrelated stock stubs;
                # count only addresses belonging to this app.
                stub_bytes=sum(int(size,16) for address,size in re.findall(r"^\s*(0x[0-9a-fA-F]+)\s+(0x[0-9a-fA-F]+)\s+linker stubs\s*$",chunk,re.M)
                               if vma<=int(address,16)<vma+n)
                row={"flags":list(flags),"linked_bytes":n,"raw":rec["raw"],"link_pass":not ret.returncode,
                     "overflow":max(0,n-limit),"veneer_stub_bytes":stub_bytes}
                results.append(row)
                if winner is None or n<winner["linked_bytes"]:winner=row
                print("A09_M0_LINKED_TRIAL",json.dumps(row),flush=True)
                save()
            finally:
                ld.write_text(stock_ld)
                assert ld.read_text()==stock_ld
                if elf.exists():elf.unlink()
        assert winner is not None
        configure(tuple(winner["flags"]))
        # Regenerate exact selected root and stack evidence; do not silently
        # reuse a preflight report from a different structural variant.
        os.environ["NEPTUN_M0_SIZE_SWEEP"]="0"
        compile_root()
        sys.path.insert(0,"/sdk/p06e4c2_f3")
        import section_audit as sa
        selected_obj=ev/"registered_root.o"
        selected_rec=next(r for r in trial["trials"] if r["flags"]==winner["flags"])
        obj_index=trial["trials"].index(selected_rec)
        source_obj=ev/("m0_size_trial_%d.o"%obj_index)
        actual,expected=sa.inspect(selected_obj),sa.inspect(source_obj)
        assert actual["inside"]==expected["inside"] and actual["outside"]==expected["outside"],"selected preflight differs from trial"
        assert set(subprocess.check_output(["arm-none-eabi-nm","-u",str(selected_obj)],text=True).splitlines())==set(subprocess.check_output(["arm-none-eabi-nm","-u",str(source_obj)],text=True).splitlines())
        trial["raw_selected_flags"]=trial["selected_flags"]
        trial["selected_flags"]=winner["flags"]
        trial["selected_trial_sha256"]=selected_rec["object_sha256"]
        trial["raw"]=selected_rec["raw"]
        trial["alignment_upper_bound"]=selected_rec["alignment_upper_bound"]
        trial["linked_selected_bytes"]=winner["linked_bytes"]
        path.write_text(json.dumps(trial,indent=2)+"\n")
        save()
        print("A09_M0_LINKED_SELECTED",json.dumps(winner),flush=True)
    except BaseException:
        # Restore the original selected compile configuration on failure.
        ld.write_text(stock_ld)
        if elf.exists():elf.unlink()
        configure(first)
        raise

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
    sys.path.insert(0,str(Path("migration_sdk/p06e4c2_f1").resolve()))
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
    assert len(sys.argv)==2 and sys.argv[1] in ("compile","audit","select_linked")
    {"compile":compile_root,"audit":audit,"select_linked":select_linked}[sys.argv[1]]()
