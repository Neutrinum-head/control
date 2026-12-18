#!/usr/bin/env python3
"""Internal linked M0 baseline. No deployment or physical-backend claim."""
import argparse,hashlib,json,pathlib,shlex,sys,re
from pathlib import Path
sdk=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(sdk/"p06e4c2_f3"))
import section_audit as sa
sys.path.insert(0,str(Path("migration_sdk/p06e4c2_f1").resolve()))
import prebuild_import_audit as ia
root=Path("mayhem")
ev=Path("evidence")
report=json.loads((ev/"root_preflight.json").read_text())
assert report["status"]=="PRELINK_PASS" and not report["missing_imports"] and not report["escaped_sections"]
pre=ev/"registered_root.o"
assert hashlib.sha256(pre.read_bytes()).hexdigest()==report["object_sha256"]
record=json.loads((ev/"root_registered_command.json").read_text())
rows=json.loads((root/"build/compile_commands.json").read_text())
matches=[r for r in rows if r["file"].endswith("/external/neptun_indicator/main.cpp")]
assert len(matches)==1 and matches[0]==record["reference"],"registered command changed"
row=matches[0]
args=row.get("arguments") or shlex.split(row["command"])
base=Path(row["directory"])
out=Path(args[args.index("-o")+1])
# GCC compile command is rooted at /havoc inside the qualified container.
assert str(base).startswith("/havoc/")
path=(base/out) if not out.is_absolute() else out
obj=root/path.relative_to("/havoc")
a,b=sa.inspect(pre),sa.inspect(obj)
assert a["inside"]==b["inside"] and a["outside"]==b["outside"],"allocated sections changed"
assert ia.imports(pre)==ia.imports(obj),"actual imports changed"
m=root/"build/firmware/application/application.map"
hits=re.findall(r"^\.external_app_neptun_indicator\s*\n\s+0x[0-9a-fA-F]+\s+(0x[0-9a-fA-F]+)",m.read_text(),re.M)
assert len(hits)==1,"linked target section not unique"
size=int(hits[0],16)
parser=argparse.ArgumentParser()
parser.add_argument("--pro-limit",type=int)
args=parser.parse_args()
limit=32768
if args.pro_limit is not None:
    from pro_p2_package import region_limit
    image=(root/"build/firmware/baseband/NIN1.bin").read_bytes()
    p0=json.loads((ev/"pro_p0_budget.json").read_text())
    assert p0["status"]=="PRO_P0_BUDGET_MEASURED"
    assert hashlib.sha256(image).hexdigest()==p0["m4_sha256"]
    assert args.pro_limit==region_limit(len(image))>32768
    assert re.search(r"^BOARD:[^=]+=PRALINE$", (root/"build/CMakeCache.txt").read_text(),re.M)
    ld=(root/"build/firmware/application/external/external.ld").read_text()
    assert re.findall(r"^\s*ram_external_app_neptun_indicator\s+\(rwx\)\s*:\s*org\s*=\s*0x[0-9A-Fa-f]+,\s*len\s*=\s*(\d+)[ \t]*$",ld,re.M)==[str(args.pro_limit)]
    limit=args.pro_limit
assert 84<=size<=limit and size%4==0,"linked region size/alignment invalid"
r={"status":"LINKED_ROOT_OBJECT_MATCH","actual_object_sha256":b["sha256"],"preflight_sha256":a["sha256"],"linked_m0_bytes":size,"linked_m0_reserve":limit-size,"region_limit":limit,"scope":"M0 linked controller; full package and runtime require separate evidence"}
(ev/"root_link_budget.json").write_text(json.dumps(r,indent=2)+"\n")
print(json.dumps(r,indent=2))
