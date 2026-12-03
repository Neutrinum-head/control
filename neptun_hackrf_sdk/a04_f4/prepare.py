#!/usr/bin/env python3
"""Apply only the F4 version and owned RX gate correction after exact F3."""
from pathlib import Path
import shutil
import subprocess

sdk=Path(__file__).resolve().parent
f3=sdk.parent/"a04_f3"
m0=Path("mayhem/firmware/application/external/neptun_ui_lab")
bb=Path("mayhem/firmware/baseband")
shared=Path("mayhem/firmware/common/baseband_sgpio.cpp")
assert subprocess.check_output(["git","hash-object",str(shared)],text=True).strip()=="3b90b918e608454332cbb6fd8809384ed5eb23bc"
assert (m0/"main.cpp").read_bytes()==(f3/"main.cpp").read_bytes()
for name in ("proc_neptun_memory.cpp","rx_m4_adapter.hpp","rx_result.hpp"):
    assert (bb/name).read_bytes()==(f3/name).read_bytes(),name
assert (bb/"rx_lifecycle.hpp").read_bytes()==(sdk.parent/"a04_f1/rx_lifecycle.hpp").read_bytes()
assert (m0/"rx_result.hpp").read_bytes()==(f3/"rx_result.hpp").read_bytes()
shutil.copyfile(sdk/"main.cpp",m0/"main.cpp")
shutil.copyfile(sdk/"rx_m4_adapter.hpp",bb/"rx_m4_adapter.hpp")
print("A04-F4 TARGET-LOCAL SGPIO10 GATE PREPARED")
