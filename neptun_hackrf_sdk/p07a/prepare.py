#!/usr/bin/env python3
"""Extend the F6-F2 prepared checkout; no changes to stock SDK sources."""
from pathlib import Path
import subprocess,shutil
root=Path('mayhem'); sdk=Path(__file__).resolve().parent; f6=sdk.parent/'p06e4c2_f6_f2'
bb=root/'firmware/baseband'; m0=root/'firmware/application/external/neptun_ui_lab'
assert (bb/'proc_neptun_memory.cpp').read_bytes()==(f6/'proc_neptun_memory.cpp').read_bytes()
assert (m0/'main.cpp').read_bytes()==(f6/'main.cpp').read_bytes()
for p,h in [
 ('firmware/common/dsp_fft.hpp','2fade8688038db999f6131e103de9fef63f8e07f'),
 ('firmware/baseband/event_m4.hpp','06b5af9d182908c2244b5475bb49159df6e37f50'),
 ('firmware/common/ui_painter.hpp','926d389b0f27c0f1204c69333452c852b89eab22'),
 ('firmware/common/ui_widget.hpp','58d629854bebc8b7330fa214d84ffb06d9668e40')]:
    assert subprocess.check_output(['git','-C',str(root),'hash-object',p],text=True).strip()==h,p
for d,n in [(bb,'spectrum_frame.hpp'),(bb,'native_fft.hpp'),(bb,'spectrum_wire.hpp'),(m0,'spectrum_wire.hpp')]:
    assert not (d/n).exists()
    shutil.copyfile(sdk/n,d/n)
shutil.copyfile(sdk/'main.cpp',m0/'main.cpp')
shutil.copyfile(sdk/'proc_neptun_memory.cpp',bb/'proc_neptun_memory.cpp')
print('P07A_TARGET_LOCAL_PREPARED')
