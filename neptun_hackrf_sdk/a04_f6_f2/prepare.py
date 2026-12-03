#!/usr/bin/env python3
"""Apply F6F2 independent editor and remove artificial preconfigure delay."""
from pathlib import Path
import shutil
sdk=Path(__file__).resolve().parent
f1=sdk.parent/"a04_f6_f1"
m0=Path("mayhem/firmware/application/external/neptun_ui_lab")
bb=Path("mayhem/firmware/baseband")
for name in ("main.cpp","channel_config.hpp","measurement_export.hpp","measurement.hpp"):
    assert (m0/name).read_bytes()==(f1/name).read_bytes(),name
assert (bb/"rx_m4_adapter.hpp").read_bytes()==(sdk.parent/"a04_f4/rx_m4_adapter.hpp").read_bytes()
for name in ("main.cpp","channel_config.hpp","measurement_export.hpp"):
    shutil.copyfile(sdk/name,m0/name)
shutil.copyfile(sdk/"rx_m4_adapter.hpp",bb/"rx_m4_adapter.hpp")
print("F6F2 INDEPENDENT EDITOR AND NO ARTIFICIAL PRECONFIGURE SLEEP")
