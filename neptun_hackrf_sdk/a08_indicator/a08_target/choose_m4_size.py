#!/usr/bin/env python3
"""Bounded source-local NIN1 size trials, actual linked images only."""
import hashlib,json,shlex,subprocess,sys
from pathlib import Path
sys.path.insert(0,"/sdk/p06e4a")
import validate_m4_baseline as m4
root=Path("/havoc")
ev=Path("/evidence")
p=root/"firmware/baseband/CMakeLists.txt"
original=p.read_text()
anchor='set(MODE_FLAGS "-Os -fno-ipa-cp -fno-ipa-sra -fno-partial-inlining -I/core_pin -I/sdk/p07a")'
assert original.count(anchor)==1
db=root/"build/compile_commands.json"
elf=root/"build/firmware/baseband/baseband_neptun_indicator.elf"
blob=elf.with_name("NIN1.bin")
def command(row):
    return row.get("arguments") or shlex.split(row["command"])
def inventory():
    rows=json.loads(db.read_text())
    target=[r for r in rows if r["file"].endswith("/baseband/proc_neptun_indicator.cpp")]
    assert len(target)==1
    others=sorted(json.dumps(r,sort_keys=True) for r in rows if r not in target)
    return command(target[0]),others
base_cmd,others=inventory()
assert "-Os" in base_cmd and "-mcpu=cortex-m4" in base_cmd and "-mfloat-abi=hard" in base_cmd
assert not any(x.startswith("-flto") or x=="-ffast-math" for x in base_cmd)
def configure(flags):
    chosen=anchor[:-2]+(" "+" ".join(flags) if flags else "")+'")'
    wanted=original.replace(anchor,chosen)
    if p.read_text()!=wanted:
        p.write_text(wanted)
        subprocess.run(["cmake","-S",".","-B","build","-DBOARD=PRALINE","-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"],cwd=root,check=True,stdout=subprocess.DEVNULL)
    cmd,rest=inventory()
    assert rest==others,"non-target compile command changed"
    assert [f for f in cmd if f not in flags]==base_cmd and all(cmd.count(f)==1 for f in flags),"unexpected NIN1 compiler flags"
def build(log):
    with log.open("w") as f:
        result=subprocess.run(["cmake","--build","build","--target","baseband_neptun_indicator.elf","--","-j2"],cwd=root,stdout=f,stderr=subprocess.STDOUT)
    if result.returncode:
        raise RuntimeError("NIN1 link failed: "+log.read_text(errors="replace")[-5000:])
    subprocess.run(["arm-none-eabi-objcopy","-O","binary",str(elf),str(blob)],check=True)
    image,_=m4.inspect_elf(elf.read_bytes())
    assert image==blob.read_bytes(),"ELF reconstruction mismatch"
    sym=m4.read_symbols(subprocess.check_output(["arm-none-eabi-readelf","-sW",str(elf)],text=True))
    heap,static=m4.layout(sym)
    return {"bytes":len(image),"sha256":hashlib.sha256(image).hexdigest(),"heap":heap,"static":static}
# Only size/inlining/alignment policy; no math, ABI, LTO or safety
# settings changed. All candidates reuse pinned SDK and existing toolchain.
variants=[(),("-falign-functions=2",),
          ("-falign-functions=2","-fno-inline-functions-called-once"),
          ("-falign-functions=2","-fno-inline-small-functions"),
          ("-falign-functions=2","-fno-inline-functions-called-once","-fno-inline-small-functions"),
          ("-falign-functions=2","-fno-inline-functions","-fno-inline-functions-called-once","-fno-inline-small-functions")]
rows=[];best=None;baseline=None
try:
    for i,flags in enumerate(variants):
        configure(flags)
        rec=build(ev/("m4_size_trial_%d.log"%i))
        rec["flags"]=list(flags)
        if i==0: baseline=rec
        assert baseline is not None
        rec["eligible"]=rec["heap"]>=baseline["heap"] and rec["static"]<=baseline["static"]
        rows.append(rec)
        print("A09_M4_SIZE_TRIAL",json.dumps(rec),flush=True)
        if rec["eligible"] and (best is None or rec["bytes"]<best["bytes"]): best=rec
    assert best is not None
    configure(tuple(best["flags"]))
    final=build(ev/"m4_size_selected.log")
    assert all(final[k]==best[k] for k in ("bytes","sha256","heap","static")),"selected link not reproducible"
    report={"baseline":baseline,"trials":rows,"selected":best,"saved_bytes":baseline["bytes"]-final["bytes"],
            "scope":"NIN1 source-local only; existing P0/P1/P2/P3 qualification unchanged"}
    (ev/"m4_size_trials.json").write_text(json.dumps(report,indent=2)+"\n")
    print("A09_M4_SIZE_SELECTED",json.dumps(report),flush=True)
except BaseException:
    # Restore generated SDK source before propagating the failure.
    p.write_text(original)
    raise
