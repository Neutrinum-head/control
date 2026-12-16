#!/usr/bin/env python3
"""F6-local, measured code-size selection. No new toolchain or linker changes."""
import json, pathlib, shlex, subprocess, sys
ROOT=pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"p06e4c2_f1"))
sys.path.insert(0,str(ROOT/"p06e4c2_f3"))
from prebuild_import_audit import command, imports, baseline, BAD, RUN, STOP
from section_audit import inspect, diff, F1_SHA, F2_SHA, LEAKS

VARIANTS=(
 ("stock",()),
 ("no_once",("-fno-inline-functions-called-once",)),
 ("no_auto",("-fno-inline-functions",)),
 ("no_small",("-fno-inline-small-functions",)),
 ("no_auto_once",("-fno-inline-functions","-fno-inline-functions-called-once")),
 ("no_auto_small",("-fno-inline-functions","-fno-inline-small-functions")),
 ("no_auto_small_once",("-fno-inline-functions","-fno-inline-small-functions","-fno-inline-functions-called-once")),
 ("no_inline",("-fno-inline",)),
 ("no_tree_sra",("-fno-tree-sra",)),
 ("no_tree_pre",("-fno-tree-pre",)),
 ("no_switch_conversion",("-fno-tree-switch-conversion",)),
 ("no_early_small",("-fno-early-inlining","-fno-inline-small-functions")),
 # Additional local size probes, same exact import/placement/linked gates.
 ("no_ipa_sra",("-fno-ipa-sra",)),
 ("no_dom",("-fno-tree-dominator-opts",)),
 ("no_guess",("-fno-guess-branch-probability",)),
 ("no_reorder",("-fno-reorder-blocks",)),
 ("no_forward",("-fno-tree-forwprop",)),
 ("no_ipa_cp",("-fno-ipa-cp",)),
 ("no_ipa_sra_once",("-fno-ipa-sra","-fno-inline-functions-called-once")),
 ("no_tail_merge",("-fno-tree-tail-merge",)),
 ("f17_detail",("-DNEPTUN_F17_DETAIL_OUTLINE",)),
 ("f182_marker_inline",("-DNEPTUN_F18_MARKER_INLINE",)),
 ("f182_keypad_inline",("-DNEPTUN_F18_KEYPAD_INLINE",)),
 ("f182_both_inline",("-DNEPTUN_F18_MARKER_INLINE","-DNEPTUN_F18_KEYPAD_INLINE")),
 ("f182_graph",("-DNEPTUN_F10F_GRAPH_CONTEXT",)),
 ("f182_graph_marker_inline",("-DNEPTUN_F10F_GRAPH_CONTEXT","-DNEPTUN_F18_MARKER_INLINE")),
 ("f17_detail_no_dom",("-DNEPTUN_F17_DETAIL_OUTLINE","-fno-tree-dominator-opts")),
 ("f17_detail_dirty",("-DNEPTUN_F17_DETAIL_OUTLINE","-fno-tree-dominator-opts","-DNEPTUN_F10E_COPY_CODEC","-DNEPTUN_F10E_IPA_UI","-DNEPTUN_F10E_IPA_STORAGE","-DNEPTUN_F10E_IPA_MATH","-DNEPTUN_F10F_DIRTY_OUTLINE")),
 ("f17_detail_graph",("-DNEPTUN_F17_DETAIL_OUTLINE","-DNEPTUN_F10F_GRAPH_CONTEXT")),
 ("f17_detail_packed",("-DNEPTUN_F17_DETAIL_OUTLINE","-DNEPTUN_F10E_PACKED_METADATA")),
 ("f17_detail_sra",("-DNEPTUN_F17_DETAIL_OUTLINE","-fno-tree-sra")),
 ("f17_detail_pre",("-DNEPTUN_F17_DETAIL_OUTLINE","-fno-tree-pre")),
 ("f17_detail_once",("-DNEPTUN_F17_DETAIL_OUTLINE","-fno-inline-functions-called-once")),
 # Source-group competitors, using identical object inspection and gates.
 # Each define selects only a reviewed exact local implementation.
 *tuple((name,("-fno-tree-dominator-opts",)+tuple("-DNEPTUN_F10E_"+x for x in groups))
        for name,groups in (
        ("packed",("PACKED_METADATA",)),
        ("copy_codec",("COPY_CODEC",)),
        ("ipa_ui",("IPA_UI",)),
        ("ipa_storage",("IPA_STORAGE",)),
        ("ipa_math",("IPA_MATH",)),
        ("ipa_ui_storage",("IPA_UI","IPA_STORAGE")),
        ("ipa_all",("IPA_UI","IPA_STORAGE","IPA_MATH")),
        ("copy_ui",("COPY_CODEC","IPA_UI")),
        ("copy_all",("COPY_CODEC","IPA_UI","IPA_STORAGE","IPA_MATH")),
        ("packed_copy",("PACKED_METADATA","COPY_CODEC")),
        ("packed_all",("PACKED_METADATA","COPY_CODEC","IPA_UI","IPA_STORAGE","IPA_MATH")),
        )),
 *tuple(("f10f_"+name,("-fno-tree-dominator-opts","-DNEPTUN_F10E_COPY_CODEC",
        "-DNEPTUN_F10E_IPA_UI","-DNEPTUN_F10E_IPA_STORAGE","-DNEPTUN_F10E_IPA_MATH")+
        tuple("-DNEPTUN_F10F_"+x for x in groups)+extra)
        for name,groups,extra in (
        ("format",("DIRECT_FORMAT",),()),
        ("graph",("GRAPH_CONTEXT",),()),
        ("dirty",("DIRTY_OUTLINE",),()),
        ("line_ipa",("LINE_IPA",),()),
        ("line_inline",("LINE_INLINE",),()),
        ("format_graph",("DIRECT_FORMAT","GRAPH_CONTEXT"),()),
        ("format_dirty",("DIRECT_FORMAT","DIRTY_OUTLINE"),()),
        ("format_line",("DIRECT_FORMAT","LINE_IPA"),()),
        ("graph_line",("GRAPH_CONTEXT","LINE_IPA"),()),
        ("all_outline",("DIRECT_FORMAT","GRAPH_CONTEXT","DIRTY_OUTLINE","LINE_IPA"),()),
        ("all_inline",("DIRECT_FORMAT","GRAPH_CONTEXT","DIRTY_OUTLINE","LINE_INLINE"),()),
        ("align2",(),("-falign-functions=2",)),
        ("all_align2",("DIRECT_FORMAT","GRAPH_CONTEXT","DIRTY_OUTLINE","LINE_IPA"),("-falign-functions=2",)),
        ("dirty_line",("DIRTY_OUTLINE","LINE_IPA"),()),
        )),
)

# F18.7 source-level competitors, not a repeated flag sweep. Direct NSP is
# measured but cannot win automatically: source availability differs.
VARIANTS += (
 ("f187_fields",next(v for n,v in VARIANTS if n=="f182_both_inline")+("-DNEPTUN_F187_FIELD_PAINTER",)),
 ("f187_direct_diagnostic",next(v for n,v in VARIANTS if n=="f182_both_inline")+("-DNEPTUN_F187_DIRECT_NSP",)),
)

def probes():
    row,args,cwd,src,_=command(pathlib.Path("/havoc"))
    if "-Os" not in args: raise RuntimeError("expected pinned -Os")
    out=pathlib.Path("/evidence");out.mkdir(exist_ok=True)
    rec=[]
    # Resource recovery: two measured winners, not the exhausted flag sweep.
    for name,flags in VARIANTS:
        if name not in ('f10f_dirty','f182_both_inline','f187_fields','f187_direct_diagnostic'):continue
        a=list(args);dest=out/(name+".o");a[a.index("-o")+1]=str(dest)
        a.extend(flags)
        with (out/(name+".log")).open("w") as log:
            status=subprocess.run(a,cwd=cwd,stdout=log,stderr=subprocess.STDOUT).returncode
        rec.append(dict(name=name,flags=list(flags),returncode=status,command=a))
    (out/"probes.json").write_text(json.dumps(rec,indent=2)+"\n")

def choose():
    ev=pathlib.Path("evidence/f6_size")
    a=inspect(pathlib.Path("f1_reference/import_audit/candidate.o"))
    b=inspect(pathlib.Path("f2_reference/import_audit/candidate.o"))
    if a["sha256"]!=F1_SHA or b["sha256"]!=F2_SHA or len(a["outside"])!=14 or diff(a["outside"],b["outside"])!={k:"new" for k in LEAKS}:
        raise RuntimeError("archived positive/negative controls mismatch")
    allowed=baseline(pathlib.Path("reference/mayhem/build/firmware/application/application.elf"))
    rows=[]
    for r in json.loads((ev/"probes.json").read_text()):
        name=r["name"];row=dict(name=name,flags=r["flags"],returncode=r["returncode"],eligible=False)
        rows.append(row)
        if r["returncode"]:continue
        try:
            p=ev/(name+".o");s=inspect(p);imp=imports(p)
            leaks=diff(a["outside"],s["outside"])
            if name=="stock" and leaks:
                for section in leaks:
                    result=subprocess.run(["readelf","-x",section,str(p)],capture_output=True,text=True)
                    print("REJECTED SECTION",section,result.stdout[:4096])
                reloc=subprocess.check_output(["readelf","-rW",str(p)],text=True)
                (ev/"stock_relocations.txt").write_text(reloc)
                group=""
                for line in reloc.splitlines():
                    if line.startswith("Relocation section"):group=line
                    elif any((" "+section+" ") in line for section in leaks):print(group,line)
            legacy=[n for n in s["inside"] if n.endswith((".fsm_text",".diag_text"))]
            missing=sorted(imp-allowed)
            row.update(raw_bytes=sum(x["size"] for x in s["inside"].values()),
                largest_sections=sorted([dict(name=k,bytes=v["size"]) for k,v in s["inside"].items()],key=lambda x:-x["bytes"])[:20],
                align_bound=sum(max(0,x["align"]-1) for x in s["inside"].values()),
                sha256=s["sha256"],outside_rejected=leaks,missing_imports=missing,legacy=legacy,
                eligible=not leaks and not missing and not legacy and BAD not in imp and RUN in imp and STOP in imp
                and not imp.intersection({"_ZN5radio20set_tuning_frequencyExb","__aeabi_lasr"}))
        except (ValueError,RuntimeError,subprocess.CalledProcessError) as e:
            row["error"]=str(e)
    for r in rows:
        if r["name"]=="f187_direct_diagnostic":r["diagnostic_only"]=True
    eligible=[r for r in rows if r["eligible"] and not r.get("diagnostic_only",False)]
    selected=min(eligible,key=lambda r:(r["raw_bytes"]+r["align_bound"],len(r["flags"]))) if eligible else None
    report=dict(status="SELECTED" if selected else "NO_ELIGIBLE_VARIANT",selected=selected,variants=rows,
        scope="Prelink size heuristic only. Exact selected build still passes original import, placement, ABI and linked gates.")
    (ev/"selection.json").write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps(report,indent=2))
    if selected is None:raise RuntimeError("No eligible candidate, no waiver")
    # Preserve the three qualified IPA flags; append only to this source.
    cm=pathlib.Path("mayhem/firmware/application/external/external.cmake")
    old=cm.read_text()
    token='set_source_files_properties(external/neptun_ui_lab/main.cpp PROPERTIES COMPILE_OPTIONS "-fno-ipa-cp;-fno-ipa-sra;-fno-partial-inlining")'
    if old.count(token)!=1:raise RuntimeError("unexpected source flag registration")
    flags=selected["flags"]
    if tuple(flags) not in [v for _,v in VARIANTS]:raise RuntimeError("unexpected variant")
    if flags:cm.write_text(old.replace(token,token[:-2]+";"+";".join(flags)+'")'))
if __name__=="__main__":
    if len(sys.argv)!=2 or sys.argv[1] not in ("probe","choose"):raise SystemExit("probe|choose")
    (probes if sys.argv[1]=="probe" else choose)()
