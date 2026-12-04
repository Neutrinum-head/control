#!/usr/bin/env python3
from pathlib import Path
import shutil
sdk=Path(__file__).resolve().parent
m0=Path("mayhem/firmware/application/external/neptun_ui_lab")
m4=Path("mayhem/firmware/baseband")
for n in ("main.cpp","spectrum_controls.hpp","setup_controls.hpp","settings_codec.hpp","channel_config.hpp","config_wire.hpp","calibration.hpp","calibration_record.hpp","measurement_export.hpp","stream_export.hpp","csv_view.hpp","plot_columns.hpp"):
    shutil.copyfile(sdk/n,m0/n)
for n in ("config_wire.hpp","target_dsp.hpp","proc_neptun_memory.cpp"):
    shutil.copyfile(sdk/n,m4/n)
print("F6 DEV overlay installed")
