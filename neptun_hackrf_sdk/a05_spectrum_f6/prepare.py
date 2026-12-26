#!/usr/bin/env python3
from pathlib import Path
import shutil
sdk=Path(__file__).resolve().parent
m0=Path("mayhem/firmware/application/external/neptun_ui_lab")
m4=Path("mayhem/firmware/baseband")
for n in ("main.cpp","micro_kernels.hpp","spectrum_controls.hpp","setup_controls.hpp","settings_codec.hpp","channel_config.hpp","config_wire.hpp","calibration.hpp","calibration_record.hpp","measurement_export.hpp","stream_export.hpp","csv_view.hpp","plot_columns.hpp","csv_wire.hpp","csv_service.hpp","native_number.hpp","setup_cursor.hpp"):
    shutil.copyfile(sdk/n,m0/n)
for n in ("micro_kernels.hpp","rx_ring_f5_f4.hpp","scan_session_f5_f3.hpp","rx_stream_f5.hpp","rx_finite_f7.hpp","config_wire.hpp","target_dsp.hpp","proc_neptun_memory.cpp","channel_config.hpp","plot_columns.hpp","csv_view.hpp","csv_wire.hpp","csv_service.hpp"):
    shutil.copyfile(sdk/n,m4/n)
for folder,name in (("neptun_core","trace_tools.hpp"),("spectrum_module","spectrum_module.hpp")):
    (m4/folder).mkdir(exist_ok=True)
    shutil.copyfile(sdk.parent/folder/name,m4/folder/name)
for target in (m0,m4):
    (target/"spectrum_module").mkdir(exist_ok=True)
    shutil.copyfile(sdk/"spectrum_module_f6.hpp",target/"spectrum_module"/"spectrum_module.hpp")
# Both include spellings are used by the pinned target; keep them identical.
shutil.copyfile(sdk/"spectrum_module_f6.hpp",m0/"spectrum_module.hpp")
shutil.copyfile(sdk/"windowed_spectrum_f6.hpp",m4/"windowed_spectrum.hpp")
shutil.copyfile(sdk/"windowed_spectrum_f6.hpp",m4/"windowed_spectrum_f6.hpp")
native_shared=("khz_geometry.hpp","native_consumers.hpp","native_records.hpp","native_csv.hpp","native_csv_service.hpp")
for n in native_shared:
    for target in (m0,m4):
        shutil.copyfile(sdk/n,target/n)
for n in ("native_controls.hpp","native_raster.hpp","native_ui.hpp","native_setup_cursor.hpp","manual_cal.hpp","waterfall_history.hpp"):
    shutil.copyfile(sdk/n,m0/n)
print("F6 DEV overlay installed")
