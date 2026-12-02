#!/usr/bin/env python3
"""Install only the A04-F1 M0 and result-wire additions in the prepared checkout."""
from pathlib import Path
import shutil

sdk=Path(__file__).resolve().parent
bb=Path("mayhem/firmware/baseband")
m0=Path("mayhem/firmware/application/external/neptun_ui_lab")
assert (m0/"main.cpp").read_bytes()==(sdk.parent/"a03_f3/main.cpp").read_bytes()
for name in ("proc_neptun_memory.cpp","rx_m4_adapter.hpp","rx_lifecycle.hpp"):
    assert (bb/name).read_bytes()==(sdk/name).read_bytes(),name
for dst in (bb,m0):
    assert not (dst/"rx_result.hpp").exists()
    assert (dst/"spectrum_wire.hpp").read_bytes()==(sdk.parent/"p07a/spectrum_wire.hpp").read_bytes()
    shutil.copyfile(sdk/"rx_result.hpp",dst/"rx_result.hpp")
shutil.copyfile(sdk/"main.cpp",m0/"main.cpp")
print("A04-F1 INTEGRATED CANDIDATE PREPARED")
