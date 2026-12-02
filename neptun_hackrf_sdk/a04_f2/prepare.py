#!/usr/bin/env python3
"""Install the A04-F2 M0-only correction after exact A04-F1 preparation."""
from pathlib import Path
import shutil

sdk=Path(__file__).resolve().parent
m0=Path("mayhem/firmware/application/external/neptun_ui_lab")
bb=Path("mayhem/firmware/baseband")
assert (m0/"main.cpp").read_bytes()==(sdk.parent/"a04_f1/main.cpp").read_bytes()
for name in ("proc_neptun_memory.cpp","rx_m4_adapter.hpp","rx_lifecycle.hpp","rx_result.hpp"):
    assert (bb/name).read_bytes()==(sdk.parent/"a04_f1"/name).read_bytes(),name
shutil.copyfile(sdk/"main.cpp",m0/"main.cpp")
print("A04-F2 M0 AUTONOMOUS CENTER PREPARED")
