#!/usr/bin/env python3
"""Apply scoped F6 after exact F5; retain F4 acquisition and F3 lifecycle."""
from pathlib import Path
import shutil
sdk=Path(__file__).resolve().parent
m0=Path("mayhem/firmware/application/external/neptun_ui_lab")
bb=Path("mayhem/firmware/baseband")
for name in ("main.cpp","measurement.hpp"):
    assert (m0/name).read_bytes()==(sdk.parent/"a04_f5"/name).read_bytes()
assert (bb/"proc_neptun_memory.cpp").read_bytes()==(sdk.parent/"a04_f3/proc_neptun_memory.cpp").read_bytes()
assert (bb/"rx_m4_adapter.hpp").read_bytes()==(sdk.parent/"a04_f4/rx_m4_adapter.hpp").read_bytes()
for name in ("main.cpp","measurement.hpp","channel_config.hpp","config_wire.hpp","measurement_export.hpp"):
    shutil.copyfile(sdk/name,m0/name)
for name in ("proc_neptun_memory.cpp","config_wire.hpp","windowed_spectrum.hpp"):
    shutil.copyfile(sdk/name,bb/name)
print("A04-F6 CONFIGURABLE SPECTRUM PREPARED")
