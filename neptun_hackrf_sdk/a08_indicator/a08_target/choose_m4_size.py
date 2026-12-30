#!/usr/bin/env python3
"""NIN1-only SDK object-library optimization; preserve every other target."""
import hashlib,json,os,re,shlex,struct,subprocess,sys
from pathlib import Path
sys.path.insert(0,"/validator_sdk/p06e4a")
import validate_m4_baseline as m4
root=Path("/havoc")
ev=Path("/evidence")
p=root/"firmware/baseband/CMakeLists.txt"
original=p.read_text()
anchor="DeclareTargets(NIN1 neptun_indicator)"
assert original.count(anchor)==1
db=root/"build/compile_commands.json"
elf=root/"build/firmware/baseband/baseband_neptun_indicator.elf"
blob=elf.with_name("NIN1.bin")
stock_dir="CMakeFiles/baseband_shared.dir/"
private_dir="CMakeFiles/neptun_indicator_shared.dir/"
nin_dir="CMakeFiles/baseband_neptun_indicator.elf.dir/"
def command(row):
    return row.get("arguments") or shlex.split(row["command"])
def is_private(row):
    return any(private_dir in x for x in command(row))
def is_shared(row):
    return any(stock_dir in x for x in command(row))
def inventory():
    rows=json.loads(db.read_text())
    private=[r for r in rows if is_private(r)]
    stock=[r for r in rows if not is_private(r)]
    return stock,private
base_rows,private=inventory()
assert not private
def is_nin(row):
    return row["file"].endswith("/baseband/proc_neptun_indicator.cpp")
base_stock=sorted(json.dumps(r,sort_keys=True) for r in base_rows if not is_nin(r))
shared={r["file"]:command(r) for r in base_rows if is_shared(r)}
assert shared and len(shared)==sum(is_shared(r) for r in base_rows)
nin=[command(r) for r in base_rows if r["file"].endswith("/baseband/proc_neptun_indicator.cpp")]
assert len(nin)==1 and "-Os" in nin[0] and "-mcpu=cortex-m4" in nin[0] and "-mfloat-abi=hard" in nin[0]
assert not any(x.startswith("-flto") or x=="-ffast-math" for x in nin[0])
def links():
    return {str(q.relative_to(root/"build")):q.read_text() for q in (root/"build").rglob("link.txt")}
base_links=links()
link_keys=[k for k in base_links if nin_dir in k]
assert len(link_keys)==1,"NIN1 link command must be independently auditable"
link_key=link_keys[0]
def inserted_only(old,new,allowed):
    # Preserve order of all original arguments and allow only specified
    # additions, including when an existing option appears more than once.
    j=0
    for x in new:
        if j<len(old) and x==old[j]: j+=1
        elif x not in allowed: return False
    return j==len(old)
def configure(flags,link_flags,native_flags=()):
    if not flags:
        wanted=original
    else:
        # Clone the exact SDK shared source list, in the same directory,
        # without editing any source file or changing the original library.
        # Only the new NIN1 target consumes the private object library.
        block="""
get_target_property(NEPTUN_NIN1_SHARED_SOURCES baseband_shared SOURCES)
add_library(neptun_indicator_shared OBJECT ${NEPTUN_NIN1_SHARED_SOURCES})
get_target_property(NEPTUN_NIN1_SOURCES baseband_neptun_indicator.elf SOURCES)
set(NEPTUN_NIN1_REPLACED)
set(NEPTUN_NIN1_COUNT 0)
foreach(NEPTUN_NIN1_SOURCE IN LISTS NEPTUN_NIN1_SOURCES)
    if(NEPTUN_NIN1_SOURCE STREQUAL "$<TARGET_OBJECTS:baseband_shared>")
        list(APPEND NEPTUN_NIN1_REPLACED "$<TARGET_OBJECTS:neptun_indicator_shared>")
        math(EXPR NEPTUN_NIN1_COUNT "${NEPTUN_NIN1_COUNT}+1")
    else()
        list(APPEND NEPTUN_NIN1_REPLACED "${NEPTUN_NIN1_SOURCE}")
    endif()
endforeach()
if(NOT NEPTUN_NIN1_COUNT EQUAL 1)
    message(FATAL_ERROR "NIN1 shared-object source identity")
endif()
set_property(TARGET baseband_neptun_indicator.elf PROPERTY SOURCES "${NEPTUN_NIN1_REPLACED}")
"""
        for flag in flags:
            block+='target_compile_options(neptun_indicator_shared PRIVATE "$<$<COMPILE_LANGUAGE:C>:'+flag+'>" "$<$<COMPILE_LANGUAGE:CXX>:'+flag+'>")\n'
        if link_flags:
            block+="target_link_libraries(baseband_neptun_indicator.elf "+" ".join(link_flags)+")\n"
        if native_flags:
            # DeclareTargets also compiles HALSRC and PLATFORMSRC. Target-
            # wide options leak into those TUs; use the unique NIN1 source.
            # APPEND preserves the original source COMPILE_FLAGS (-Os).
            block+="set_property(SOURCE proc_neptun_indicator.cpp APPEND PROPERTY COMPILE_OPTIONS "+" ".join(native_flags)+")\n"
        wanted=original.replace(anchor,anchor+"\n"+block)
    if p.read_text()!=wanted:
        p.write_text(wanted)
        subprocess.run(["cmake","-S",".","-B","build","-DBOARD=PRALINE","-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"],cwd=root,check=True,stdout=subprocess.DEVNULL)
    stock,private=inventory()
    actual_stock=sorted(json.dumps(r,sort_keys=True) for r in stock if not is_nin(r))
    if actual_stock!=base_stock:
        # Keep the failure fatal; preserve exact changed commands for diagnosis.
        from collections import Counter
        expected,actual=Counter(base_stock),Counter(actual_stock)
        (ev/"m4_scope_mismatch.json").write_text(json.dumps({
            "missing":list((expected-actual).elements()),
            "added":list((actual-expected).elements()),
            "native_flags":list(native_flags)},indent=2)+"\n")
    assert actual_stock==base_stock,"original compiler commands changed"
    current_nin=[command(r) for r in stock if is_nin(r)]
    assert len(current_nin)==1
    assert inserted_only(nin[0],current_nin[0],set(native_flags)),"unexpected NIN1 compiler command"
    for f in native_flags:
        assert current_nin[0].count(f)==nin[0].count(f)+1
    # Permit exactly one explicitly selected native LTO flag, only when
    # the linker and the private library both use the qualified plugin.
    # Never allow other LTO forms, fast-math, ABI or target changes.
    allowed_native={"-Wdouble-promotion","-Wno-error=double-promotion",
                    "-DNEPTUN_A09_ADAPTIVE=1","-DNEPTUN_A09_SIMD=1",
                    "-flto","-fno-inline-functions-called-once",
                    "-DNEPTUN_A09_STRUCTURAL=1","-DNEPTUN_A09_OUTLINE=1","-DNEPTUN_A09_SHARED=1",
                    "-DNEPTUN_A09_EXPONENT_BITS=1","-DNEPTUN_A09_DIAG_ONCE=1",
                    "-DNEPTUN_A09_COMPACT_SQRT=1","-DNEPTUN_A09_SPLIT_PIPELINE=1",
                    "-DNEPTUN_A09_PREPARED=1","-DNEPTUN_A09_UNIFIED_BITS=1",
                    "-DNEPTUN_A09_FAST_INDICATION=1","-DNEPTUN_A09_SHARED_WORKSPACE=1",
                    "-DNEPTUN_A09_LINEAR_ACT=1","-DNEPTUN_A09_LINEAR_ACT_FP32=1",
                    "-fno-inline-small-functions","-fno-inline-functions",
                    "-fno-tree-dominator-opts","-fno-tree-sra","-fno-tree-pre",
                    "-fno-ipa-cp","-fno-ipa-sra","-falign-functions=2",
                    "-DNEPTUN_A09_M4_COMPACT_SETUP=1","-DNEPTUN_A09_M4_SETUP_ONCE=1","-DNEPTUN_A09_HARMONY=1","-DNEPTUN_A09_HARMONY_FULL=1",
                    "-DNEPTUN_A09_LOG_PAIR=1","-DNEPTUN_A09_SPECTRAL_Q31=1",
                    "-DNEPTUN_A09_NATIVE_ENV_SQRT=1",
                    "-DNEPTUN_A09_HOLD_COMPACT=1","-DNEPTUN_A09_HOLD_RATIO=1","-DNEPTUN_A09_HOLD_EXACT=1",
                    "-DNEPTUN_A09_COMMON_ENERGY=1"}
    # One precisely enumerated native-only candidate, not a global
    # change of SDK flags or numeric/ABI semantics. Retain all scope checks.
    compact_flags=("-fipa-sra","-fipa-cp","-fno-reorder-blocks")
    if tuple(native_flags)==base_harmony[3]+compact_flags:
        assert os.environ.get("NEPTUN_BUILD_ROLE")!="rf_cal"
        assert tuple(flags)==base_harmony[1] and tuple(link_flags)==base_harmony[2]
        allowed_native.update(compact_flags)
    assert set(native_flags)<=allowed_native
    assert len(native_flags)==len(set(native_flags))
    actual_lto=[f for f in current_nin[0] if f.startswith("-flto")]
    assert actual_lto==(["-flto"] if "-flto" in native_flags else [])
    assert "-ffast-math" not in current_nin[0]
    if actual_lto:
        assert "-flto" in flags and "-flto" in link_flags
        assert "-fuse-linker-plugin" in link_flags and "-Werror=lto-type-mismatch" in link_flags
        assert "-Wl,--undefined=chThdExit" in link_flags and "-Wl,--undefined=_vectors" in link_flags
    if flags:
        assert len(private)==len(shared) and {r["file"] for r in private}==set(shared),"private SDK source inventory differs"
        for r in private:
            old=shared[r["file"]]
            cmd=command(r)
            normalized=[x.replace(private_dir,stock_dir) for x in cmd]
            # The assembly startup and IRQ routines retain exact flags.
            if Path(r["file"]).suffix.lower() in (".s",".asm"):
                assert normalized==old,"assembly command changed"
            else:
                assert inserted_only(old,normalized,set(flags)),"private compiler flags escaped scope"
                for f in flags:
                    assert normalized.count(f)==old.count(f)+1,(r["file"],f)
                opt=[f for f in normalized if f in ("-O0","-O1","-O2","-O3","-Os","-Ofast","-Og")]
                assert opt[-1]==flags[0],(r["file"],opt)
    else:
        assert not private
    current=links()
    assert {k:v for k,v in current.items() if k!=link_key}=={k:v for k,v in base_links.items() if k!=link_key},"stock link commands changed"
    old=shlex.split(base_links[link_key])
    new=shlex.split(current[link_key])
    if flags:
        assert any(private_dir in x for x in new) and not any(stock_dir in x for x in new)
        normalized=[x.replace(private_dir,stock_dir) for x in new]
        assert inserted_only(old,normalized,set(link_flags)),"unexpected NIN1 link command"
        for f in link_flags:
            assert normalized.count(f)==old.count(f)+1
    else:
        assert old==new
def vector_identity(image):
    nm=subprocess.check_output(["arm-none-eabi-nm","-S","--defined-only",str(elf)],text=True)
    symbols={}
    vector_size=0
    for line in nm.splitlines():
        f=line.split()
        if len(f)<3: continue
        try: addr=int(f[0],16)
        except ValueError: continue
        if f[-1]=="_vectors":
            assert len(f)>=4 and addr==0
            vector_size=int(f[1],16)
        if f[-2] in ("T","t","W","w"):
            symbols.setdefault(addr&~1,set()).add(f[-1])
    assert vector_size>=8 and vector_size%4==0 and vector_size<=len(image)
    words=struct.unpack_from("<"+"I"*(vector_size//4),image)
    entries=[]
    for address in words[1:]:
        if address:
            assert address&1 and (address&~1)<len(image),"invalid vector target"
            entries.append(sorted(symbols.get(address&~1,())))
            assert entries[-1],"vector target not symbolized"
        else: entries.append([])
    return {"stack":words[0],"handlers":entries}
def build(log):
    with log.open("w") as f:
        result=subprocess.run(["cmake","--build","build","--target","baseband_neptun_indicator.elf","--","-j2"],cwd=root,stdout=f,stderr=subprocess.STDOUT)
    if result.returncode:
        raise RuntimeError("NIN1 link failed: "+log.read_text(errors="replace")[-4000:])
    subprocess.run(["arm-none-eabi-objcopy","-O","binary",str(elf),str(blob)],check=True)
    # Capture startup evidence even when the strict ELF validator rejects
    # a trial. KEEP(vectors) is a linker GC root, not necessarily an LTO root.
    # Never repair or rewrite vector bytes after linking.
    raw=blob.read_bytes()
    ranked=subprocess.check_output(["arm-none-eabi-nm","-S","--defined-only",str(elf)],text=True)
    (log.with_suffix(".startup.txt")).write_text(
        "first_32_bytes="+raw[:32].hex()+"\n"+
        subprocess.check_output(["arm-none-eabi-readelf","-SW",str(elf)],text=True)+ranked)
    ranges=[];fp64=[]
    for line in ranked.splitlines():
        fields=line.split()
        if len(fields)==4 and re.fullmatch(r"__aeabi_(?:d\w+|[fiu]2d|[iu]?l2d|ui2d)",fields[3]):
            start,size=int(fields[0],16),int(fields[1],16)
            ranges.append((start,start+size));fp64.append(line)
    total=0;end=0
    for lo,hi in sorted(ranges):
        total+=max(0,hi-max(lo,end));end=max(end,hi)
    (log.with_suffix(".fp64.txt")).write_text("\n".join(fp64)+"\n")
    # Track complete wide-division symbol removal, rather than claiming
    # savings from a changed call site. Address aliases count only once.
    division={}
    for line in ranked.splitlines():
        fields=line.split()
        if len(fields)==4 and re.fullmatch(r"__(?:aeabi_[ul]*ldivmod|[u]?divmoddi4|[u]?divdi3|[u]?moddi3)",fields[3]):
            division[fields[3]]=(int(fields[0],16),int(fields[1],16))
    div_end=0;div_bytes=0
    for addr,size in sorted(set(division.values())):
        div_bytes+=max(0,addr+size-max(addr,div_end));div_end=max(div_end,addr+size)
    (log.with_suffix(".wide_division.json")).write_text(json.dumps({"symbols":division,"bytes":div_bytes},indent=2)+"\n")
    promotion=sum("[-Wdouble-promotion]" in x for x in log.read_text(errors="replace").splitlines())
    image,_=m4.inspect_elf(elf.read_bytes())
    assert image==blob.read_bytes(),"ELF reconstruction mismatch"
    sym=m4.read_symbols(subprocess.check_output(["arm-none-eabi-readelf","-sW",str(elf)],text=True))
    heap,static=m4.layout(sym)
    vectors=vector_identity(image)
    # ChibiOS 2.6 _port_thread_start invokes the thread work function
    # and then chThdExit through basic asm. LTO cannot infer that edge.
    # Require the actual direct BL and a defined real text symbol;
    # no stub, weak substitute, or ignored unresolved reference.
    symbols=subprocess.check_output(["arm-none-eabi-nm","--defined-only",str(elf)],text=True)
    targets=[int(m.group(1),16)&~1 for m in re.finditer(r"^([0-9a-fA-F]+) [Tt] chThdExit$",symbols,re.M)]
    assert len(targets)==1 and 0<targets[0]<len(image),"thread exit text symbol missing"
    disasm=subprocess.check_output(["arm-none-eabi-objdump","-d","--disassemble=_port_thread_start",str(elf)],text=True)
    calls=[int(m.group(1),16)&~1 for m in re.finditer(r"\bbl(?:\.w)?\s+([0-9a-fA-F]+)\s+<chThdExit>",disasm)]
    assert calls==targets,"ChibiOS thread-return call edge missing"
    (log.with_suffix(".thread_exit.txt")).write_text(disasm)
    return {"bytes":len(image),"sha256":hashlib.sha256(image).hexdigest(),"heap":heap,"static":static,"vectors":vectors,"thread_exit_edge":True,"fp64_runtime_bytes":total,"promotion_warnings":promotion,"wide_division_bytes":div_bytes,"wide_division_symbols":sorted(division)}
def same_vectors(a,b):
    if a["stack"]!=b["stack"] or len(a["handlers"])!=len(b["handlers"]):return False
    return all((not x and not y) or bool(set(x)&set(y)) for x,y in zip(a["handlers"],b["handlers"]))
# HAL, original shared library and stock images stay unchanged. Only
# audited native NIN1 defines and warning flags are permitted in addition.
# LTO may also consume the unique NIN1 TU in explicitly scoped trials.
# Keep the actual startup table as an explicit LTO root: hardware reads
# it at address zero, independently of C/C++ call graph references.
# Existing ELF, MSP, vector identity and thread exit gates stay strict.
variants=[
    ("baseline",(),()),
    ("private_shared_size",("-Os","-falign-functions=2"),()),
    ("private_shared_lto_speed",("-O3","-flto","-falign-functions=2"),("-flto","-fuse-linker-plugin","-O3","-Werror=lto-type-mismatch","-Wl,--undefined=chThdExit","-Wl,--undefined=_vectors")),
    ("private_shared_lto_size",("-Os","-flto","-falign-functions=2"),("-flto","-fuse-linker-plugin","-Os","-Werror=lto-type-mismatch","-Wl,--undefined=chThdExit","-Wl,--undefined=_vectors"))
]
# Keep all previous variants and qualify adaptive combinations in the same
# private LTO-size build. Only eligible actual linked images can win.
variants=[(n,f,l,()) for n,f,l in variants]
_,size_flags,size_link,_=variants[-1]
audit=("-Wdouble-promotion","-Wno-error=double-promotion")
for suffix,defines in (
    ("audit",()),
    ("fp32",("-DNEPTUN_A09_ADAPTIVE=1",)),
    ("simd",("-DNEPTUN_A09_SIMD=1",)),
    ("fp32_simd",("-DNEPTUN_A09_ADAPTIVE=1","-DNEPTUN_A09_SIMD=1"))):
    variants.append(("private_shared_lto_size_"+suffix,size_flags,size_link,audit+defines))
# Native+private SDK interprocedural optimization, without parallel
# FP32/FP64 implementations in the selected trial. Keep all earlier
# baselines and SIMD comparisons. The source-only HOST oracles are unchanged.
for suffix,extra in (
    ("native_lto",("-flto",)),
    ("native_lto_simd",("-flto","-DNEPTUN_A09_SIMD=1")),
    ("native_lto_simd_outline",("-flto","-DNEPTUN_A09_SIMD=1","-fno-inline-functions-called-once"))):
    variants.append(("private_shared_lto_size_"+suffix,size_flags,size_link,audit+extra))
# Three source-architecture trials, same qualified full native LTO.
for suffix,extra in (
    ("structural",("-DNEPTUN_A09_STRUCTURAL=1",)),
    ("structural_outline",("-DNEPTUN_A09_STRUCTURAL=1","-DNEPTUN_A09_OUTLINE=1")),
    ("structural_shared",("-DNEPTUN_A09_STRUCTURAL=1","-DNEPTUN_A09_SHARED=1"))):
    variants.append(("private_shared_lto_size_"+suffix,size_flags,size_link,audit+("-flto",)+extra))
# Exact binary64 exponent/mantissa arithmetic, native-only. Retain the
# entire previous trial inventory so #587 numeric behavior remains a candidate.
variants.append(("private_shared_lto_size_exponent_bits",size_flags,size_link,
                 audit+("-flto","-DNEPTUN_A09_EXPONENT_BITS=1")))
# F1 diagnostic retirement. The classify-bits experiment is rejected:
# #600/#601 failed the unchanged binary64 smooth reference at line 592.
# Keep its exact source and failure evidence in commit 30c6a0ac history;
# never admit that candidate by suppressing its failed assertion.
variants.append(("private_shared_lto_size_diag_once",size_flags,size_link,
                 audit+("-flto","-DNEPTUN_A09_DIAG_ONCE=1")))
# Targeted exact arithmetic and source-boundary trials, not global
# optimizer switches. Preserve all 16 preceding eligible comparisons.
for suffix,extra in (
    ("compact_sqrt",("-DNEPTUN_A09_COMPACT_SQRT=1",)),
    ("split_pipeline",("-DNEPTUN_A09_SPLIT_PIPELINE=1",)),
    ("compact_sqrt_split",("-DNEPTUN_A09_COMPACT_SQRT=1","-DNEPTUN_A09_SPLIT_PIPELINE=1"))):
    variants.append(("private_shared_lto_size_diag_"+suffix,size_flags,size_link,
                 audit+("-flto","-DNEPTUN_A09_DIAG_ONCE=1")+extra))
# Retain the actual #615 winner and compare only compatible, existing
# exact numerical kernels and source-local outlining. The combined
# numerical branch is replayed against the unchanged HOST/UBSan oracle.
# OUTLINE changes function boundaries, not the RF/DSP algorithm.
for suffix,extra in (
    ("compact_sqrt_exponent",("-DNEPTUN_A09_EXPONENT_BITS=1",)),
    ("compact_sqrt_outline",("-DNEPTUN_A09_OUTLINE=1",)),
    ("compact_sqrt_exponent_outline",("-DNEPTUN_A09_EXPONENT_BITS=1","-DNEPTUN_A09_OUTLINE=1"))):
    variants.append(("private_shared_lto_size_diag_"+suffix,size_flags,size_link,
                     audit+("-flto","-DNEPTUN_A09_DIAG_ONCE=1","-DNEPTUN_A09_COMPACT_SQRT=1")+extra))
# Exact prepared-channel math and existing guarded FP32 spectral path.
# Compare with the unchanged #621 winner. Keep baseline and all previous
# candidates; only a strictly smaller eligible linked image may win.
for suffix,extra in (
    ("prepared",("-DNEPTUN_A09_PREPARED=1",)),
    ("prepared_adaptive",("-DNEPTUN_A09_PREPARED=1","-DNEPTUN_A09_ADAPTIVE=1"))):
    variants.append(("private_shared_lto_size_diag_"+suffix,size_flags,size_link,
                     audit+("-flto","-DNEPTUN_A09_DIAG_ONCE=1","-DNEPTUN_A09_COMPACT_SQRT=1","-DNEPTUN_A09_OUTLINE=1")+extra))
# One exact scalar implementation for every native consumer; no new
# FP32 fallback pair. Retain the measured #623 winner as a comparison.
variants.append(("private_shared_lto_size_diag_unified_bits",size_flags,size_link,
                 audit+("-flto","-DNEPTUN_A09_DIAG_ONCE=1","-DNEPTUN_A09_COMPACT_SQRT=1","-DNEPTUN_A09_OUTLINE=1","-DNEPTUN_A09_UNIFIED_BITS=1")))
# User-approved indicator precision: qualify each alternative through
# independent exact-reference and candidate behavior tests before linking.
# Keep the measured #633 baseline and all 25 earlier candidates.
for suffix,extra in (
    ("fast_indication",("-DNEPTUN_A09_FAST_INDICATION=1",)),
    ("shared_workspace",("-DNEPTUN_A09_SHARED_WORKSPACE=1",)),
    ("fast_shared",("-DNEPTUN_A09_FAST_INDICATION=1","-DNEPTUN_A09_SHARED_WORKSPACE=1"))):
    variants.append(("private_shared_lto_size_diag_"+suffix,size_flags,size_link,
        audit+("-flto","-DNEPTUN_A09_DIAG_ONCE=1","-DNEPTUN_A09_COMPACT_SQRT=1",
               "-DNEPTUN_A09_OUTLINE=1","-DNEPTUN_A09_UNIFIED_BITS=1")+extra))
# -O3 is already in the original stock command. Use a separate explicit
# final -O3 for the private variant, verified by count and last position.
# Two new finite ACT variants only: same exact decision path for
# AVG/AUTO/GUARD/AUDIO, shared integer rounding for spectral and wire.
# Keep the complete old inventory available without focused mode.
base=next(v for v in variants if v[0]=="private_shared_lto_size_diag_unified_bits")
for suffix,extra in (
    ("linear_act",("-DNEPTUN_A09_LINEAR_ACT=1",)),
    ("linear_act_fp32",("-DNEPTUN_A09_LINEAR_ACT=1","-DNEPTUN_A09_LINEAR_ACT_FP32=1"))):
    variants.append(("private_shared_lto_size_diag_"+suffix,base[1],base[2],base[3]+extra))
# #641 linked winner: exact LINEAR_ACT saves 200 B; 96 B remain.
# The new code graph has not been measured with these local GCC options.
# No change to algorithms, FP semantics, SDK source or hardware contracts.
linear=next(v for v in variants if v[0]=="private_shared_lto_size_diag_linear_act")
new_names=[]
for suffix,extra in (
    ("no_once",("-fno-inline-functions-called-once",)),
    ("no_small",("-fno-inline-small-functions",)),
    ("no_inline",("-fno-inline-functions","-fno-inline-small-functions")),
    ("no_dom",("-fno-tree-dominator-opts",)),
    ("no_sra",("-fno-tree-sra",)),
    ("no_pre",("-fno-tree-pre",)),
    ("no_ipa",("-fno-ipa-cp","-fno-ipa-sra")),
    ("align2",("-falign-functions=2",)),
    ("no_dom_no_once",("-fno-tree-dominator-opts","-fno-inline-functions-called-once"))):
    name=linear[0]+"_"+suffix
    new_names.append(name)
    variants.append((name,linear[1],linear[2],linear[3]+extra))
# #643: no further saving from all nine new compiler flags.
# Preserve historical experiments as nonfocused diagnostics, but now
# qualify only source-local reuse of exact setup kernels and validated
# ownership. No changed RF algorithms or numeric precision.
setup_names=[]
for suffix,extra in (
    ("compact_setup",("-DNEPTUN_A09_M4_COMPACT_SETUP=1",)),
    ("setup_once",("-DNEPTUN_A09_M4_SETUP_ONCE=1",)),
    ("compact_setup_once",("-DNEPTUN_A09_M4_COMPACT_SETUP=1","-DNEPTUN_A09_M4_SETUP_ONCE=1"))):
    name=linear[0]+"_"+suffix
    setup_names.append(name)
    variants.append((name,linear[1],linear[2],linear[3]+extra))
harmony=linear[0]+"_harmony"
variants.append((harmony,linear[1],linear[2],linear[3]+("-DNEPTUN_A09_M4_COMPACT_SETUP=1","-DNEPTUN_A09_HARMONY=1")))
full=harmony+"_full"
base_harmony=next(v for v in variants if v[0]==harmony)
variants.append((full,base_harmony[1],base_harmony[2],base_harmony[3]+("-DNEPTUN_A09_HARMONY_FULL=1",)))
# New source-local exact numeric candidates. Keep measured #667 baseline.
pair=harmony+"_log_pair"
q31=pair+"_q31"
variants.append((pair,base_harmony[1],base_harmony[2],base_harmony[3]+("-DNEPTUN_A09_LOG_PAIR=1",)))
variants.append((q31,base_harmony[1],base_harmony[2],base_harmony[3]+("-DNEPTUN_A09_LOG_PAIR=1","-DNEPTUN_A09_SPECTRAL_Q31=1")))
# #671 ruled out both extra log/Q31 images for the current budget.
# Keep their nonfocused inventory and exact HOST oracles; focus actual
# native attribution on the qualified HARMONY route and the IQ hot loop.
env_sqrt=harmony+"_env_sqrt"
variants.append((env_sqrt,base_harmony[1],base_harmony[2],base_harmony[3]+("-DNEPTUN_A09_NATIVE_ENV_SQRT=1",)))
# #677: HARMONY/env_sqrt both 28084 B and two VSQRT with no
# sqrtf call edges. Keep the trial in the historical inventory; focus
# on recovery of the +72 B HOLD overhead without changing the reserve.
hold_compact=harmony+"_hold_compact"
hold_ratio=harmony+"_hold_ratio"
for name,define in ((hold_compact,"COMPACT"),(hold_ratio,"RATIO"),(harmony+"_hold_exact","EXACT")):
    variants.append((name,base_harmony[1],base_harmony[2],base_harmony[3]+("-DNEPTUN_A09_HOLD_"+define+"=1",)))
# Functional ACT-only energy candidate; do not select it for the
# separate RF-CAL image. Historical exact trials remain available.
energy=harmony+"_common_energy"
energy_hold=energy+"_hold"
variants.append((energy,base_harmony[1],base_harmony[2],base_harmony[3]+("-DNEPTUN_A09_COMMON_ENERGY=1",)))
variants.append((energy_hold,base_harmony[1],base_harmony[2],base_harmony[3]+("-DNEPTUN_A09_COMMON_ENERGY=1","-DNEPTUN_A09_HOLD_COMPACT=1")))
compact_native=harmony+"_compact_native"
if os.environ.get("NEPTUN_BUILD_ROLE")!="rf_cal":
    variants.append((compact_native,base_harmony[1],base_harmony[2],base_harmony[3]+("-fipa-sra","-fipa-cp","-fno-reorder-blocks")))
if os.environ.get("NEPTUN_BUILD_ROLE")=="rf_cal":
    variants=[v for v in variants if v[0] not in (energy,energy_hold)]
if os.environ.get("NEPTUN_A09_FOCUSED")=="1":
    # #685 measured +1800/+1848 B for the prepared FP32 variants.
    # Stop repeating failed resource candidates; keep their source/oracles
    # and nonfocused inventory. Qualify the actual finite owner directly.
    names=("baseline",harmony) if os.environ.get("NEPTUN_BUILD_ROLE")=="rf_cal" else ("baseline",harmony,compact_native)
    variants=[v for v in variants if v[0] in names]
    assert tuple(v[0] for v in variants)==names
rows=[];best=None;baseline=None
try:
    for i,(name,flags,link_flags,native_flags) in enumerate(variants):
        # Scope mismatch is fatal, not a candidate size failure.
        configure(flags,link_flags,native_flags)
        try:
            rec=build(ev/("m4_size_trial_%d.log"%i))
        except (RuntimeError,ValueError,AssertionError,subprocess.CalledProcessError) as exc:
            if i==0:raise
            rec={"name":name,"flags":list(flags),"link_flags":list(link_flags),"native_flags":list(native_flags),"eligible":False,"reason":str(exc)}
            rows.append(rec);print("A09_M4_SDK_TRIAL_REJECTED",json.dumps(rec),flush=True)
            continue
        rec.update(name=name,flags=list(flags),link_flags=list(link_flags),native_flags=list(native_flags))
        if name in (harmony,env_sqrt,compact_native):
            asm_text=subprocess.check_output(["arm-none-eabi-objdump","-d","-C",str(elf)],text=True)
            (ev/("m4_"+name+"_disassembly.txt")).write_text(asm_text)
            rec["vsqrt_instructions"]=len(re.findall(r"\bvsqrt\.f32\b",asm_text))
            rec["sqrtf_call_edges"]=len(re.findall(r"\b(?:bl|blx|b\.w)\b.*<[^>]*sqrtf[^>]*>",asm_text))
            print("A09_ENV_SQRT_ATTRIBUTION",json.dumps({k:rec[k] for k in ("name","bytes","vsqrt_instructions","sqrtf_call_edges")}),flush=True)
        if i==0:baseline=rec
        assert baseline is not None
        rec["eligible"]=rec["heap"]>=baseline["heap"] and rec["static"]<=baseline["static"] and same_vectors(baseline["vectors"],rec["vectors"])
        rows.append(rec)
        print("A09_M4_SDK_TRIAL",json.dumps({k:v for k,v in rec.items() if k!="vectors"}),flush=True)
        if rec["eligible"] and (best is None or rec["bytes"]<best["bytes"]):best=rec
    assert best is not None
    configure(tuple(best["flags"]),tuple(best["link_flags"]),tuple(best["native_flags"]))
    final=build(ev/"m4_size_selected.log")
    disassembly=subprocess.check_output(["arm-none-eabi-objdump","-d","-C",str(elf)],text=True)
    (ev/"m4_selected_disassembly.txt").write_text(disassembly)
    caller="";edges=[]
    for line in disassembly.splitlines():
        if re.match(r"^[0-9a-fA-F]+ <.*>:$",line):
            caller=line
        if re.search(r"\b(?:bl|blx|b\.w)\b.*<__(?:aeabi_|udivmoddi4|divmoddi4|adddf3|subdf3|muldf3|divdf3)",line):
            edges.append(caller+"\n"+line)
    (ev/"m4_selected_numeric_edges.txt").write_text("\n".join(edges)+"\n")
    assert all(final[k]==best[k] for k in ("bytes","sha256","heap","static","vectors","thread_exit_edge")),"selected SDK link not reproducible"
    report={"baseline":baseline,"trials":rows,"selected":best,"saved_bytes":baseline["bytes"]-final["bytes"],
            "scope":"NIN1 private SDK and exact audited source-local optional native LTO/defines only; all other compile/link commands, ABI probes, physical budget and P0/P1/P2/P3 unchanged; HW timing not tested"}
    (ev/"m4_size_trials.json").write_text(json.dumps(report,indent=2)+"\n")
    print("A09_M4_SIZE_SELECTED",json.dumps({"saved_bytes":report["saved_bytes"],"scope":report["scope"],"selected":{k:v for k,v in best.items() if k!="vectors"}}),flush=True)
except BaseException:
    p.write_text(original)
    raise
