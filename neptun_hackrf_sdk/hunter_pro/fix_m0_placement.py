#!/usr/bin/env python3
"""HP03 F3: make all M0-private C++ symbols follow the stock external-app linker rule.
The M4 and host default namespaces and the binary wire layout are unchanged.
"""
import hashlib
from pathlib import Path
import subprocess
import tempfile
import sys

def require(ok,msg):
    if not ok: raise SystemExit(msg)

require(len(sys.argv)==2,"expected extracted source directory")
d=Path(sys.argv[1])
records={
    "hunter_pro_measurement.hpp":("d983080cfa9c51e9d2c4026d326edf4a6deceb5a9ff9f1e08595b191abf03c53","hunter_pro"),
    "p02_protocol.hpp":("23cc837005c79b6f62225905219d9a02e701ca1245d48f147b5e3bfa706936e7","hunter_pro::p02"),
    "p02_sdk_bridge.hpp":("2cf8f1354e682a774ea485f2d24ecc18e37c2c5657f457c3f81ab994a5054369","hunter_pro::p02"),
    "hunter_pro_p03_m0.hpp":("3550b3d814c34f74868a498fdc4c0adfaad80938ed21ee5266b274746e7c8560","hunter_pro::p02"),
    "history.hpp":("3e869aa3a332ce3769529c31c29ee0cd1981c6dd41b2fb363a626f7d9599ce1b","hunter_pro::p03"),
}
changes={}
for name,(digest,ns) in records.items():
    p=d/name
    raw=p.read_bytes()
    require(hashlib.sha256(raw).hexdigest()==digest,"unexpected F2 input "+name)
    anchor=("namespace "+ns+" {").encode()
    require(raw.count(anchor)==1,"namespace anchor "+name)
    replacement=("#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)\n"
        "namespace ui::external_app::neptun_ui_lab::"+ns+" {\n"
        "#else\nnamespace "+ns+" {\n#endif").encode()
    changes[p]=raw.replace(anchor,replacement)
for p,raw in changes.items():
    p.write_bytes(raw)
    print("HP03_F3_SHA256",hashlib.sha256(raw).hexdigest(),p.name)

# Compile actual math, protocol and history tests under the M0 namespace.
# The original tests were already checked before patching. No target SDK stubs.
with tempfile.TemporaryDirectory(prefix="hp03_m0_namespace_") as tmp:
    tmp=Path(tmp)
    for name in ("test_measurement","test_iq","test_p02","test_history"):
        src=tmp/("wrapper_"+name+".cpp")
        src.write_text('#include "history.hpp"\nnamespace hunter_pro=ui::external_app::neptun_ui_lab::hunter_pro;\n#include "'+(d.resolve()/(name+'.cpp')).as_posix()+'"\n')
        for flags in (["-O2"],["-O1","-g","-fsanitize=undefined","-fno-sanitize-recover=all"]):
            exe=tmp/name
            subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-DHP03_M0_NAMESPACE_TEST","-I"+str(d.resolve()),*flags,str(src),"-o",str(exe)],check=True)
            subprocess.run([str(exe)],check=True)
    # Compare host object geometry for the two namespace variants.
    src=tmp/"geometry.cpp"
    src.write_text('''#include "history.hpp"
#include <cstdio>
#ifdef HP03_M0_NAMESPACE_TEST
namespace hp=ui::external_app::neptun_ui_lab::hunter_pro;
#else
namespace hp=hunter_pro;
#endif
int main(){
    using namespace hp;
    using namespace hp::p02;
    std::printf("%zu %zu %zu %zu %zu %zu %zu %zu %zu %zu %zu %zu\\n",
      sizeof(FrameSpec),alignof(FrameSpec),sizeof(Event),alignof(Event),
      sizeof(Config),alignof(Config),sizeof(Report),alignof(Report),
      sizeof(Mailbox),alignof(Mailbox),offsetof(Mailbox,config),offsetof(Mailbox,payload));
}
''')
    results=[]
    for flags in ([],["-DHP03_M0_NAMESPACE_TEST"]):
        exe=tmp/"geometry"
        subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-I"+str(d.resolve()),*flags,str(src),"-o",str(exe)],check=True)
        results.append(subprocess.check_output([str(exe)]))
    require(results[0]==results[1],"host layout changed")
    print("HP03_M0_NAMESPACE_HOST_UBSAN_AND_GEOMETRY_PASS",results[0].decode().strip())
