#!/usr/bin/env python3
from pathlib import Path
import shutil
sdk=Path(__file__).resolve().parent
root=sdk.parent
m0=Path("mayhem/firmware/application/external/neptun_ui_lab")
for name in ("main.cpp","channel_config.hpp","measurement_export.hpp"):
    assert (m0/name).read_bytes()==(root/"a04_f7_target"/name).read_bytes(),name
    shutil.copyfile(sdk/name,m0/name)
shutil.copyfile(sdk/"stream_export.hpp",m0/"stream_export.hpp")
shutil.copyfile(root/"spectrum_module/spectrum_module.hpp",m0/"spectrum_module.hpp")
print("F7F3 INTEGRATION PREPARED")
