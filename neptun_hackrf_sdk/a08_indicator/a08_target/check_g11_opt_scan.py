#!/usr/bin/env python3
"""Compare real scan methods against frozen G11, using mock read-only entries."""
from pathlib import Path
import subprocess
import tempfile
import sys

t = Path(__file__).resolve().parent
root = t.parents[2]
base = "6291e384e0d367fe3a4dfe6443c3ede5045185db"


def original(name, rev=base):
    return subprocess.check_output(["git", "show", rev + ":" +
        (t/name).relative_to(root).as_posix()], cwd=root).decode()


def extract(src, start, stop):
    a = src.index(start)
    return src[a:src.index(stop, a)]


def code(src):
    part = extract(src, "struct VisitGeometry", "// One admission implementation")
    sig = "VisitGeometry visit_geometry(unsigned j,uint64_t cursor)const{"
    assert part.count(sig) == 1
    part = part.replace(sig, sig + "++visits;")
    prime = extract(src, "void prime_next(){", "const auto& e=rx_entry(j);")
    prime = prime.replace("void prime_next(){", "unsigned nominate(){")
    prime = prime.replace("if(!rx_enabled(j))return;", "if(!rx_enabled(j))return 6;")
    if "auto plan=visit_geometry(j,rx_state(j).cursor);" not in prime:
        assert "const auto plan=visit_geometry(j,rx_state(j).cursor);" in src
        prime += "if(!rx_enabled(j))return 6;\nconst auto plan=visit_geometry(j,rx_state(j).cursor);\n"
    return part + "\nVisitGeometry selected{};\n" + prime + """
        if(translated && reject){
            candidates&=uint8_t(~(1u<<j));continue;
        }
        selected=plan;return j;}}
    """


with tempfile.TemporaryDirectory(prefix="g11-scan-") as tmp:
    p = Path(tmp)
    ref = p/"g11"
    ref.mkdir()
    for f in ("band_plan.hpp","adaptive_rate.hpp","rx_cycle.hpp"):
        (ref/f).write_text(original(f), encoding="utf-8")
    for kind, src in (("base",original("native_root.cpp")),
                      ("d16",original("native_root.cpp","2e634656b847b79979f7bbaabc21df48e86daceb")),
                      ("opt",(t/"native_root.cpp").read_text(encoding="utf-8"))):
        extra = ""
        if kind == "opt":
            extra = extract(src,"void invalidate_rx(unsigned j)", "    __attribute__((noipa)) void refresh_and_resume()")
        (p/(kind+".inc")).write_text(code(src)+extra, encoding="utf-8")
    flags = ["-O1","-fsanitize=undefined","-fno-sanitize-recover=all"] if "--ubsan" in sys.argv else ["-O2"]
    exe = p/"scan.exe"
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror",*flags,
                    "-I"+str(t),"-I"+str(p),str(t/"test_g11_opt_scan.cpp"),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
