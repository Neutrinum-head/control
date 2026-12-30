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
                      ("d18",original("native_root.cpp","7baae1570c7e79bdcc46b88d56d2e86ef1c2eda4")),
                      ("d19",original("native_root.cpp","f1b831a80e05310a50f53036abd1d027a4ae35ee")),
                      ("opt",(t/"native_root.cpp").read_text(encoding="utf-8"))):
        extra = ""
        if kind in ("opt","d19"):
            only = extract(src,"const bool only=", "const bool solo=rc::solo_pair")
            extra = "bool solo_test(unsigned j,bool muted){"+only+"return only;}\n"
            assert src.count("refresh_membership();")==2
            assert "refresh_membership();" in extract(src,"bank_divider_=", "reset_channels(Reset::Start)")
            ret = "uint8_t" if kind == "opt" else "void"
            extra += extract(src,ret+" refresh_membership()", "// One prepared geometry")
            if kind == "opt":
                extra += extract(src,"void invalidate_rx(unsigned j)", "    __attribute__((noipa)) void refresh_and_resume()")
        if kind in ("opt","d18"):
            rf = extract(src[src.index("void prime_next(){"):],
                         "if(!reset_gain(j)){fail_live();return;}\n" + ("        // An exact match" if kind=="opt" else "#endif\n        // Fixed"),
                         "session_.capture.slice=slice;")
            rf = "#if !defined(NEPTUN_RF_CAL_ROLE)\n"+rf.split("\n",1)[1]
            assert "rfctl::frequency_matches" in rf
            (p/(kind+"_rf.inc")).write_text(rf,encoding="utf-8")
        (p/(kind+".inc")).write_text(code(src)+extra, encoding="utf-8")
    flags = ["-O1","-fsanitize=undefined","-fno-sanitize-recover=all"] if "--ubsan" in sys.argv else ["-O2"]
    exe = p/"scan.exe"
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror",*flags,
                    "-I"+str(t),"-I"+str(p),str(t/"test_g11_opt_scan.cpp"),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
    body=extract((t/"native_root.cpp").read_text(), "static unsigned first_pending(", "    __attribute__((noipa)) uint32_t reuse_analog")
    probe=p/"pending.cpp"
    probe.write_text("#include <cstdint>\n#include <cassert>\n"+body+"""
int main(){
    for(unsigned n=1;n<=6;n++)for(unsigned start=0;start<n;start++)
    for(unsigned mask=0;mask<(1u<<n);mask++){
        unsigned expected=n;
        for(unsigned i=0;i<n;i++)if(mask&(1u<<((start+i)%n))){expected=(start+i)%n;break;}
        assert(first_pending(start,n,mask)==expected);
    }
}
""")
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror",*flags,str(probe),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
    print("D30_PENDING_PASS")
