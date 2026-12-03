#!/usr/bin/env python3
"""F7 internal target preparation. Prior versions immutable."""
from pathlib import Path
import shutil
sdk=Path(__file__).resolve().parent
root=sdk.parent
m0=Path("mayhem/firmware/application/external/neptun_ui_lab")
bb=Path("mayhem/firmware/baseband")
for name in ("main.cpp","channel_config.hpp","measurement_export.hpp"):
    assert (m0/name).read_bytes()==(root/"a04_f6_f2"/name).read_bytes(),name
assert (m0/"measurement.hpp").read_bytes()==(root/"a04_f6_f1/measurement.hpp").read_bytes()
assert (bb/"rx_m4_adapter.hpp").read_bytes()==(root/"a04_f6_f2/rx_m4_adapter.hpp").read_bytes()
for name in ("proc_neptun_memory.cpp","config_wire.hpp","windowed_spectrum.hpp"):
    assert (bb/name).read_bytes()==(root/"a04_f6"/name).read_bytes(),name
for name in ("main.cpp","channel_config.hpp","measurement.hpp","measurement_export.hpp","config_wire.hpp","calibration.hpp","range_export.hpp"):
    shutil.copyfile(sdk/name,m0/name)
for name in ("proc_neptun_memory.cpp","config_wire.hpp","target_dsp.hpp"):
    shutil.copyfile(sdk/name,bb/name)
shutil.copyfile(root/"a04_f7/measurement_core.hpp",bb/"measurement_core.hpp")
shutil.copyfile(root/"a04_f7_range/range_capture.hpp",m0/"range_capture.hpp")
shutil.copyfile(root/"a04_f7/measurement_core.hpp",m0/"measurement_core.hpp")
print("F7 INTERNAL TARGET PREPARED")
