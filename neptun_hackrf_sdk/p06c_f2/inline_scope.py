#!/usr/bin/env python3
"""F2 diagnostic: source-local size-inlining budget, no global flags."""
import json
import shlex
import sys
from pathlib import Path
CMAKE = Path("mayhem/firmware/application/external/external.cmake")
OUT = Path("evidence")
FLAG = "--param=max-inline-insns-size=128"
TARGET = "/firmware/application/external/neptun_ui_lab/main.cpp"
def require(ok, msg):
    if not ok:
        raise RuntimeError(msg)
def prepare():
    text = CMAKE.read_text()
    require(text.count('set_source_files_properties(external/neptun_ui_lab/main.cpp PROPERTIES COMPILE_OPTIONS') == 1, "missing proven IPA scope")
    require("max-inline-insns-size" not in text, "unexpected existing override")
    patch = '\n# F2 experimental size inlining budget, only NEPTUN source\nset_property(SOURCE external/neptun_ui_lab/main.cpp APPEND PROPERTY COMPILE_OPTIONS "' + FLAG + '")\n'
    CMAKE.write_text(text + patch)
    (OUT / "F2_inline_patch.txt").write_text(patch)
def verify():
    commands = json.loads(Path("mayhem/build/compile_commands.json").read_text())
    target, others = [], []
    for item in commands:
        args = item.get("arguments") or shlex.split(item["command"])
        hits = [x for x in args if "max-inline-insns-size" in x]
        if item["file"].replace("\\", "/").endswith(TARGET):
            target.append({"file": item["file"], "hits": hits})
            require(hits == [FLAG], "unexpected target option")
            require("-Os" in args and not any(x in args for x in ("-O0","-O1","-O2","-O3","-Ofast","-Og","-flto")), "optimization mode changed")
        elif hits:
            others.append({"file": item["file"], "hits": hits})
    report = {"entries": len(commands), "target": target, "others": others, "pass": len(target)==1 and not others}
    (OUT / "F2_inline_scope.json").write_text(json.dumps(report,indent=2)+"\n")
    require(report["pass"],"inline scope mismatch")
    print("F2 INLINE SCOPE PASS")
if __name__ == "__main__":
    require(len(sys.argv)==2 and sys.argv[1] in ("prepare","verify"),"expected prepare or verify")
    (prepare if sys.argv[1]=="prepare" else verify)()
