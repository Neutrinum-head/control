#!/usr/bin/env python3
"""Apply A04-F3 only to the exact prepared F2 target, not shared SDK files."""
from pathlib import Path
import shutil
sdk=Path(__file__).resolve().parent
m0=Path("mayhem/firmware/application/external/neptun_ui_lab")
bb=Path("mayhem/firmware/baseband")
assert (m0/"main.cpp").read_bytes()==(sdk.parent/"a04_f2/main.cpp").read_bytes()
for name in ("proc_neptun_memory.cpp","rx_m4_adapter.hpp","rx_result.hpp","rx_lifecycle.hpp"):
    assert (bb/name).read_bytes()==(sdk.parent/"a04_f1"/name).read_bytes(),name
assert (m0/"rx_result.hpp").read_bytes()==(sdk.parent/"a04_f1/rx_result.hpp").read_bytes()
for name in ("proc_neptun_memory.cpp","rx_m4_adapter.hpp","rx_result.hpp"):
    shutil.copyfile(sdk/name,bb/name)
for name in ("main.cpp","rx_result.hpp"):
    shutil.copyfile(sdk/name,m0/name)
print("A04-F3 REPEATED FINITE RX PREPARED")
