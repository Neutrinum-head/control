#!/usr/bin/env python3
"""Internal linked M0 baseline. No deployment or physical-backend claim."""
import hashlib,json,pathlib,shlex,sys,re
from pathlib import Path
sdk=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(sdk/"p06e4c2_f3"))
import section_audit as sa
sys.path.insert(0,str(sdk/"p06e4c2_f1"))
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
assert 84<=size<=32768 and size%4==0,"linked region size/alignment invalid"
r={"status":"LINKED_ROOT_OBJECT_MATCH","actual_object_sha256":b["sha256"],"preflight_sha256":a["sha256"],"linked_m0_bytes":size,"linked_m0_reserve":32768-size,"scope":"M0 linked controller; full package and runtime require separate evidence"}
(ev/"root_link_budget.json").write_text(json.dumps(r,indent=2)+"\n")
print(json.dumps(r,indent=2))
