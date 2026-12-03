#!/usr/bin/env python3
"""Only replace the M0 frequency-input components after the exact F6 prep."""
from pathlib import Path
import shutil
sdk=Path(__file__).resolve().parent
f6=sdk.parent/"a04_f6"
m0=Path("mayhem/firmware/application/external/neptun_ui_lab")
bb=Path("mayhem/firmware/baseband")
for name in ("main.cpp","channel_config.hpp","measurement.hpp","measurement_export.hpp"):
    assert (m0/name).read_bytes()==(f6/name).read_bytes(),name
for name in ("proc_neptun_memory.cpp","config_wire.hpp","windowed_spectrum.hpp"):
    assert (bb/name).read_bytes()==(f6/name).read_bytes(),name
assert (bb/"rx_m4_adapter.hpp").read_bytes()==(sdk.parent/"a04_f4/rx_m4_adapter.hpp").read_bytes()
for name in ("main.cpp","channel_config.hpp","measurement.hpp","measurement_export.hpp"):
    shutil.copyfile(sdk/name,m0/name)
print("A04-F6F1 full tuning input prepared; M4 unchanged")
