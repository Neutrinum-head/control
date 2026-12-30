#!/usr/bin/env python3
"""Compile the qualified ABI probe using actual candidate TU flags."""
import json,pathlib,shlex,sys
sys.path.insert(0,"/abi_sdk")
import abi_probe as a
db=json.loads((a.ROOT/"build/compile_commands.json").read_text())
items=a.items()
results=[]
for core,suffix,event in (("m0","/firmware/application/external/neptun_indicator/main.cpp","application/event_m0.cpp"),
                          ("m4","/firmware/baseband/proc_neptun_indicator.cpp","baseband/event_m4.cpp")):
    rows=[x for x in db if x["file"].endswith(suffix)]
    a.require(len(rows)==1,"candidate TU command count "+core)
    row=rows[0]
    args=row.get("arguments") or shlex.split(row["command"])
    cwd=pathlib.Path(row["directory"])
    src=(cwd/pathlib.Path(row["file"])).resolve()
    idx=[i for i,x in enumerate(args) if not x.startswith("-") and (cwd/pathlib.Path(x)).resolve()==src]
    a.require(len(idx)==1,"candidate source argument count")
    event_path=a.ROOT/"firmware"/event
    args[idx[0]]=str(event_path)
    (a.OUT/("candidate_command_"+core+".json")).write_text(json.dumps(row,indent=2)+"\n")
    results.append(a.compile_one([{"file":str(event_path),"directory":str(cwd),"arguments":args}],core,items))
aliases=a.validate(*results)
report={"status":"E4B_ABI_BASELINE_PASS","fields_compared":len(results[0]),
        "shared_size":results[0]["sizeof.SharedMemory"],"shared_alignment":results[0]["alignof.SharedMemory"],
        "aliases":aliases,"scope":"candidate TU flags; no runtime proof"}
(a.OUT/"candidate_ABI_report.json").write_text(json.dumps(report,indent=2)+"\n")
print(json.dumps(report,indent=2))
