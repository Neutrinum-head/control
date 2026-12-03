#!/usr/bin/env python3
"""Install F5 M0 measurement only after the exact F4 preparation."""
from pathlib import Path
import shutil
sdk=Path(__file__).resolve().parent
f4=sdk.parent/"a04_f4"
m0=Path("mayhem/firmware/application/external/neptun_ui_lab")
bb=Path("mayhem/firmware/baseband")
assert (m0/"main.cpp").read_bytes()==(f4/"main.cpp").read_bytes()
assert (bb/"rx_m4_adapter.hpp").read_bytes()==(f4/"rx_m4_adapter.hpp").read_bytes()
for name in ("proc_neptun_memory.cpp","rx_result.hpp"):
    assert (bb/name).read_bytes()==(sdk.parent/"a04_f3"/name).read_bytes(),name
assert not (m0/"measurement.hpp").exists()
shutil.copyfile(sdk/"main.cpp",m0/"main.cpp")
shutil.copyfile(sdk/"measurement.hpp",m0/"measurement.hpp")
print("A04-F5 M0 NUMERICAL MEASUREMENT PREPARED; M4 UNCHANGED")
