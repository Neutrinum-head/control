#!/usr/bin/env python3
"""Nondeployable stock-link A/B experiments. Never export or run these variants."""
import collections
import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

REF_SHA = "240e6a878373fa6b747864a62db08d1ea1e4ea0b89260faa9af25987ea4eeeab"
SUBS = {
    "radio": ("radio::set_tuning_frequency(center,false)", "true"),
    "converter": ("portapack::persistent_memory::config_converter()", "false"),
    "correction": ("portapack::persistent_memory::config_freq_rx_correction()", "0"),
}
SYMBOLS = {
    "radio": "_ZN5radio20set_tuning_frequencyExb",
    "converter": "_ZN9portapack17persistent_memory16config_converterEv",
    "correction": "_ZN9portapack17persistent_memory25config_freq_rx_correctionEv",
}

def require(ok, message):
    if not ok:
        raise ValueError(message)

def sha(path):
    with Path(path).open("rb") as f:
        h = hashlib.sha256()
        for block in iter(lambda: f.read(1024*1024), b""):
            h.update(block)
        return h.hexdigest()

def rewrite(source, removed):
    for key in removed:
        a,b = SUBS[key]
        require(source.count(a)==1, "expected exactly one diagnostic expression: "+key)
        source = source.replace(a,b,1)
    return source

def readelf(flag, path):
    exe = shutil.which("arm-none-eabi-readelf") or shutil.which("readelf")
    require(exe, "readelf unavailable")
    return subprocess.check_output([exe, flag, str(path)], text=True, env=dict(os.environ, LC_ALL="C"))

def imports(path):
    names = set()
    for line in readelf("-sW", path).splitlines():
        f = line.split()
        if len(f)==8 and f[0].endswith(":") and f[6]=="UND":
            names.add(f[7])
    return names

def stock_symbols(path):
    groups = collections.defaultdict(list)
    for line in readelf("-sW", path).splitlines():
        f = line.split(None, 7)
        if len(f)!=8 or not f[0].endswith(":") or f[3] not in ("FUNC","OBJECT") or f[6] in ("UND","ABS"):
            continue
        address,size = int(f[1],16),int(f[2])
        if address < 0x100000 and size:
            groups[(f[7],f[3],f[4])].append((address,size))
    return {k:sorted(v) for k,v in groups.items()}

def stock_load(path):
    # First file-backed flash LOAD in ARM ELF32 little-endian executable.
    with Path(path).open("rb") as f:
        h = f.read(52)
        require(h[:7]==b"\x7fELF\x01\x01\x01", "expected ELF32 LE")
        v = struct.unpack("<16sHHIIIIIHHHHHH", h)
        require(v[1:4]==(2,40,1) and v[9]==32 and v[10]>0, "expected ARM executable")
        f.seek(v[5])
        ph = [struct.unpack("<8I",f.read(32)) for _ in range(v[10])]
        zero = [x for x in ph if x[0]==1 and x[2]==x[3]==0 and x[4]>0]
        require(len(zero)==1, "ambiguous flash LOAD")
        x=zero[0]
        f.seek(x[1])
        data=f.read(x[4])
        require(len(data)==x[4],"short LOAD")
    return data, x[5]

def normalize_stamp(data):
    # Same exact offsets and date/time checks as P05; diagnostic only.
    out=bytearray(data)
    for off,n,fmt in ((0xbdb83,11,"%b %d %Y"),(0xbdbaa,8,"%H:%M:%S")):
        if off+n>=len(data) or data[off+n]!=0:
            return None
        try:
            datetime.datetime.strptime(data[off:off+n].decode("ascii"),fmt)
        except (ValueError,UnicodeError):
            return None
        out[off:off+n]=bytes(n)
    return bytes(out)

def compare(reference, candidate):
    a,am=stock_load(reference)
    b,bm=stock_load(candidate)
    sa,sb=stock_symbols(reference),stock_symbols(candidate)
    changes=[]
    for k in sorted(sa.keys() | sb.keys()):
        if sa.get(k)!=sb.get(k):
            changes.append({"name":k[0],"type":k[1],"bind":k[2],"reference":sa.get(k),"candidate":sb.get(k)})
    na,nb=normalize_stamp(a),normalize_stamp(b)
    return {
        "reference_load_size":len(a),"candidate_load_size":len(b),
        "reference_load_memsz":am,"candidate_load_memsz":bm,
        "raw_load_identical":a==b and am==bm,
        "stamp_offsets_valid":na is not None and nb is not None,
        "normalized_load_identical":na is not None and nb is not None and na==nb and am==bm,
        "reference_symbol_groups":len(sa),"candidate_symbol_groups":len(sb),
        "changed_symbol_groups":len(changes),"changes":changes,
        "scope":"Diagnostic flash LOAD and named low-address symbols only; not full firmware/ABI/PPMA QA.",
    }

def write_json(path, value):
    Path(path).write_text(json.dumps(value,indent=2)+"\n")

def matrix(reference, out):
    reference=Path(reference)
    require(sha(reference)==REF_SHA,"wrong reference ELF")
    out=Path(out)
    out.mkdir(parents=True,exist_ok=True)
    root=Path("/havoc")
    sys.path.insert(0,"/neptun_sdk/p06e4c2_f1")
    from prebuild_import_audit import command
    _,args,cwd,src,_=command(root)
    obj=(cwd/args[args.index("-o")+1]).resolve()
    elf=cwd/"application.elf"
    amap=cwd/"application.map"
    link=cwd/"CMakeFiles/application.elf.dir/link.txt"
    require(all(p.is_file() for p in (src,obj,elf,amap,link)), "missing exact built input/link command")
    require(root/"build" in obj.parents,"object outside build")
    original=src.read_bytes()
    source=original.decode("utf-8")
    for key,(a,_) in SUBS.items():
        require(source.count(a)==1,"candidate source differs: "+key)
    original_imports=imports(obj)
    require(all(n in original_imports for n in SYMBOLS.values()),"expected new imports absent")
    original_hashes={str(p):sha(p) for p in (src,obj,elf,amap,link)}
    variants=[
        ("repeat_original",()),
        ("without_radio",("radio",)),
        ("without_converter",("converter",)),
        ("without_correction",("correction",)),
        ("without_offsets",("converter","correction")),
        ("without_three",("radio","converter","correction")),
    ]
    summary={"status":"DIAGNOSTIC_ONLY","original_hashes":original_hashes,"variants":[]}
    with tempfile.TemporaryDirectory(prefix="f7-stock-link-") as temp:
        backups={}
        for p in (obj,elf,amap):
            q=Path(temp)/p.name
            shutil.copyfile(p,q)
            backups[p]=q
        try:
            write_json(out/"original_vs_reference.json",compare(reference,elf))
            for name,removed in variants:
                modified=rewrite(source,removed)
                src.write_bytes(modified.encode("utf-8"))
                record={"name":name,"removed_test_expressions":removed,"nondeployable":True}
                summary["variants"].append(record)
                log=out/(name+".log")
                with log.open("w") as f:
                    cp=subprocess.run(args,cwd=cwd,stdout=f,stderr=subprocess.STDOUT)
                    record["compile_rc"]=cp.returncode
                    if cp.returncode:
                        write_json(out/"summary.json",summary)
                        continue
                    actual=imports(obj)
                    record["imports_added"]=sorted(actual-original_imports)
                    record["imports_removed"]=sorted(original_imports-actual)
                    intended={SYMBOLS[k] for k in removed}
                    require(not intended&actual,"diagnostic removal did not remove specified import")
                    record["isolated_import_delta"]=(actual==original_imports-intended)
                    require(sha(link)==original_hashes[str(link)],"link command changed")
                    cp=subprocess.run(["cmake","-E","cmake_link_script",str(link),"--verbose=1"],
                                      cwd=cwd,stdout=f,stderr=subprocess.STDOUT)
                    record["link_rc"]=cp.returncode
                if cp.returncode:
                    write_json(out/"summary.json",summary)
                    continue
                cmp=compare(reference,elf)
                write_json(out/(name+"_vs_reference.json"),cmp)
                record.update({k:v for k,v in cmp.items() if k!="changes"})
                same=compare(backups[elf],elf)
                record["same_as_original_flash_and_symbols"]=same["raw_load_identical"] and same["changed_symbol_groups"]==0
                write_json(out/"summary.json",summary)
                if name=="repeat_original":
                    require(record["isolated_import_delta"] and record["same_as_original_flash_and_symbols"],
                            "original link not reproducible; stop A/B inference")
        finally:
            src.write_bytes(original)
            for p,q in backups.items():
                shutil.copyfile(q,p)
            require(all(sha(p)==v for p,v in original_hashes.items()),"failed restoring original input/evidence")
            summary["original_restored"]=True
            write_json(out/"summary.json",summary)
    print(json.dumps(summary,indent=2))

if __name__=="__main__":
    if len(sys.argv)!=4 or sys.argv[1] not in ("compare","matrix"):
        raise SystemExit("usage: stock_link_diag.py compare REFERENCE.elf CANDIDATE.elf | matrix REFERENCE.elf OUTDIR")
    if sys.argv[1]=="compare":
        print(json.dumps(compare(sys.argv[2],sys.argv[3]),indent=2))
    else:
        matrix(sys.argv[2],sys.argv[3])
