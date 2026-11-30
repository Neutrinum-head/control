#!/usr/bin/env python3
from pathlib import Path
import subprocess
def require(ok,msg):
    if not ok: raise ValueError(msg)
r=Path("mayhem")
p=r/"firmware/baseband/CMakeLists.txt"
s=p.read_text()
require("NME2" not in s and "neptun_memory" not in s,"M4 tag/target collision")
header=(r/"firmware/common/spi_image.hpp").read_text().replace(" ","")
require("'N','M','E','2'" not in header,"existing M4 tag")
anchor="DeclareTargets(PSAN spec_an)"
require(s.count(anchor)==1,"registration anchor")
target=p.parent/"proc_neptun_memory.cpp"
require(not target.exists(),"existing source")
target.write_bytes(Path("neptun_hackrf_sdk/p06e4c2/proc_neptun_memory.cpp").read_bytes())
block="""
# NEPTUN E4C2 external-only
set(NEPTUN_SAVED_ADD_TO_FIRMWARE ${add_to_firmware})
set(NEPTUN_SAVED_MODE_CPPSRC ${MODE_CPPSRC})
set(add_to_firmware FALSE)
set(MODE_CPPSRC proc_neptun_memory.cpp)
DeclareTargets(NME2 neptun_memory)
set(MODE_CPPSRC ${NEPTUN_SAVED_MODE_CPPSRC})
set(add_to_firmware ${NEPTUN_SAVED_ADD_TO_FIRMWARE})
"""
p.write_text(s.replace(anchor,anchor+"\n"+block))
diff=subprocess.check_output(["git","-C",str(r),"diff","--","firmware/baseband/CMakeLists.txt"],text=True)
Path("evidence/E4C2_m4_registration.diff").write_text(diff)
print("EXTERNAL_ONLY_M4_REGISTERED")
