#!/usr/bin/env python3
from pathlib import Path
import shutil
sdk=Path(__file__).resolve().parent
root=sdk.parent
m0=Path("mayhem/firmware/application/external/neptun_ui_lab")
for name in ("main.cpp","measurement_export.hpp","stream_export.hpp"):
    assert (m0/name).read_bytes()==(root/"a04_f7_f3"/name).read_bytes(),name
    shutil.copyfile(sdk/name,m0/name)
for name in ("spectrum_controls.hpp","keypad_entry.hpp","settings_codec.hpp","plot_columns.hpp","setup_controls.hpp"):
    shutil.copyfile(sdk/name,m0/name)
for folder,names in (("neptun_core",("trace_tools.hpp","frequency_range.hpp")),("spectrum_module",("spectrum_module.hpp",))):
    (m0/folder).mkdir(exist_ok=True)
    for name in names:
        shutil.copyfile(root/folder/name,m0/folder/name)
print("A05 SPECTRUM INTEGRATION PREPARED")
