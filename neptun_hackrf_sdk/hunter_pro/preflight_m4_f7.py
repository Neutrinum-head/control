#!/usr/bin/env python3
"""Compile the actual M4 candidate TU early, retaining stack-usage evidence."""
import json
import pathlib
import shlex
import subprocess
root=pathlib.Path("/havoc")
out=pathlib.Path("/evidence")
db=json.loads((root/"build/compile_commands.json").read_text())
rows=[x for x in db if x["file"].endswith("/firmware/baseband/proc_hunter_pro.cpp")]
assert len(rows)==1,"unexpected M4 compile command count"
row=rows[0]
args=row.get("arguments") or shlex.split(row["command"])
assert "-mcpu=cortex-m4" in args and "-DPRALINE" in args
assert args.count("-o")==1 and args.count("-c")==1
assert not any(x in args for x in ("-MD","-MMD","-MF","-MT","-MQ"))
assert not any(x.startswith("-flto") for x in args)
assert pathlib.Path(row["directory"]).is_dir()
args[args.index("-o")+1]=str(out/"hp07_m4.o")
if "-fstack-usage" not in args: args.append("-fstack-usage")
(out/"HP07_M4_compile_command.json").write_text(json.dumps(args,indent=2)+"\n")
subprocess.run(args,cwd=row["directory"],check=True)
assert (out/"hp07_m4.o").stat().st_size>0
assert (out/"hp07_m4.su").stat().st_size>0
print("HP07_M4_OBJECT_COMPILE_PASS; stack usage evidence retained; NOT full stack qualification")
