#!/usr/bin/env python3
"""Install only HUNTER M0 into already prepared F7-F3 build workspace."""
from pathlib import Path
import shutil
sdk=Path(__file__).resolve().parent
root=sdk.parent
m0=Path("mayhem/firmware/application/external/neptun_ui_lab")
assert (m0/"main.cpp").read_bytes()==(root/"a04_f7_f3/main.cpp").read_bytes()
source=(sdk/"main.cpp").read_text(encoding="utf-8")
for obsolete in ("SpectrumPlot","configure_trace","plot.trace","neptun_module::Trace","neptun_module::Column"):
    assert obsolete not in source, f"obsolete continuous spectrum code: {obsolete}"
assert "THR dBFS" not in source and "draft_threshold_" not in source
assert "hunter_bench::features(" not in source and "hunter_bench::relative_features(" not in source
assert "struct Feature {" not in (sdk/"lab_features.hpp").read_text(encoding="utf-8")
for obsolete in ("pending_setting_", "pending_delta_", "bind_setting(", "select_setting(", "setting_row("):
    assert obsolete not in source, f"obsolete settings UI: {obsolete}"
for obsolete in ("recent_[", "recent_count_", "class LogPanel", "show_row("):
    assert obsolete not in source, f"obsolete event list: {obsolete}"
for name in ("main.cpp","lab_features.hpp","profile_csv.hpp"):
    shutil.copyfile(sdk/name,m0/name)
print("HUNTER NATIVE M0 PREPARED; F7 M4 AND WIRE UNCHANGED")

