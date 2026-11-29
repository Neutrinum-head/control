#!/usr/bin/env python3
"""Adapt upstream PR #3435 only to our source; do not change shared flags."""
import json
import shlex
import subprocess
import sys
from pathlib import Path

FLAGS = ("-fno-ipa-cp", "-fno-ipa-sra", "-fno-partial-inlining")
ROOT = Path("mayhem")
CMAKE = ROOT / "firmware/application/external/external.cmake"
OUT = Path("evidence")
SOURCE = "/firmware/application/external/neptun_ui_lab/main.cpp"

def require(ok, msg):
    if not ok:
        raise RuntimeError(msg)

def prepare():
    text = CMAKE.read_text()
    require(text.count("external/neptun_ui_lab/main.cpp") == 1, "unexpected registered source")
    require(not any(f in text for f in FLAGS), "unexpected existing IPA options")
    patch = '\n# NEPTUN F3: scoped adaptation of upstream Mayhem PR #3435.\n'
    patch += 'set_source_files_properties(external/neptun_ui_lab/main.cpp PROPERTIES COMPILE_OPTIONS "' + ';'.join(FLAGS) + '")\n'
    CMAKE.write_text(text + patch)
    diff = subprocess.check_output(["git", "-C", str(ROOT), "diff", "--", "firmware/application/external/external.cmake"], text=True)
    (OUT / "F3_external_cmake.diff").write_text(diff)
    print(patch)

def verify():
    commands = json.loads((ROOT / "build/compile_commands.json").read_text())
    target = []
    others = []
    for item in commands:
        args = item.get("arguments") or shlex.split(item["command"])
        is_target = item["file"].replace("\\", "/").endswith(SOURCE)
        present = [f for f in FLAGS if f in args]
        if is_target:
            target.append({"file": item["file"], "flags": present, "command": args})
            require(all(args.count(f) == 1 for f in FLAGS), "target flag absent or repeated")
            require(not any(f in args for f in ("-fipa-cp", "-fipa-sra", "-fpartial-inlining", "-flto")), "conflicting target flag")
        elif present:
            others.append({"file": item["file"], "flags": present})
    report = {"entries": len(commands), "target": target, "unexpected_other_sources": others,
              "pass": len(target) == 1 and not others}
    (OUT / "F3_compile_scope.json").write_text(json.dumps(report, indent=2) + "\n")
    require(report["pass"], "IPA scope verification failed")
    print("IPA scope PASS:", len(commands), "compile commands; exactly one target")

if __name__ == "__main__":
    require(len(sys.argv) == 2 and sys.argv[1] in ("prepare", "verify"), "expected prepare or verify")
    (prepare if sys.argv[1] == "prepare" else verify)()
