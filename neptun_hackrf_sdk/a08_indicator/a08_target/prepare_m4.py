#!/usr/bin/env python3
"""Register the actual INDICATOR M4 as an external-only image."""
from pathlib import Path
import subprocess,os
role=os.environ.get("NEPTUN_BUILD_ROLE","indicator")
assert role in ("indicator","rf_cal")
prefix="#define NEPTUN_RF_CAL_ROLE 1\n" if role=="rf_cal" else "#define NEPTUN_INDICATOR_WIRE_V1 1\n"
r=Path("mayhem")
p=r/"firmware/baseband/CMakeLists.txt"
s=p.read_text()
assert "NIN1" not in s and "neptun_indicator" not in s
assert "'N','I','N','1'" not in (r/"firmware/common/spi_image.hpp").read_text().replace(" ","")
anchor="DeclareTargets(PSAN spec_an)"
assert s.count(anchor)==1
target=p.parent/"proc_neptun_indicator.cpp"
assert not target.exists()
target.write_text(prefix+'#include "/sdk/a08_indicator/a08_target/native_processor.cpp"\n')
block="""
# NEPTUN INDICATOR external-only
set(NEPTUN_A08_SAVED_ADD_TO_FIRMWARE ${add_to_firmware})
set(NEPTUN_A08_SAVED_MODE_CPPSRC ${MODE_CPPSRC})
set(NEPTUN_A08_SAVED_MODE_FLAGS "${MODE_FLAGS}")
set(add_to_firmware FALSE)
set(MODE_CPPSRC proc_neptun_indicator.cpp)
set(MODE_FLAGS "-Os -fno-ipa-cp -fno-ipa-sra -fno-partial-inlining -I/core_pin -I/sdk/p07a")
DeclareTargets(NIN1 neptun_indicator)
set(MODE_FLAGS "${NEPTUN_A08_SAVED_MODE_FLAGS}")
set(MODE_CPPSRC ${NEPTUN_A08_SAVED_MODE_CPPSRC})
set(add_to_firmware ${NEPTUN_A08_SAVED_ADD_TO_FIRMWARE})
"""
p.write_text(s.replace(anchor,anchor+"\n"+block))
Path("evidence/m4_registration.diff").write_text(subprocess.check_output(
    ["git","-C",str(r),"diff","--","firmware/baseband/CMakeLists.txt"],text=True))
print("A08_EXTERNAL_ONLY_M4_REGISTERED")
