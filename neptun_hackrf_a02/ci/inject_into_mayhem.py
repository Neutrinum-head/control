#!/usr/bin/env python3
"""Insert NEPTUN MB A02 into the exact pinned Mayhem external app list."""
from pathlib import Path
import subprocess
expected="834076356ef40c1cd5160a920ce6d912e83db427"
root=Path("mayhem")
head=subprocess.check_output(["git","-C",str(root),"rev-parse","HEAD"], text=True).strip()
assert head == expected, f"Ref mismatch {head}"
f=root/"firmware/application/external/external.cmake"
s=f.read_text()
assert s.count("\texternal/spec_an/ui_spec_an.cpp")==1
assert s.count("\tspec_an\n\tsdusb")==1
assert "neptun_mb/main.cpp" not in s
s=s.replace("\texternal/spec_an/ui_spec_an.cpp",
 "\texternal/spec_an/ui_spec_an.cpp\n\t# NEPTUN MULTIBAND A02 - standalone RX-only external app\n\texternal/neptun_mb/main.cpp\n\texternal/neptun_mb/ui_neptun_mb.cpp")
s=s.replace("\tspec_an\n\tsdusb","\tspec_an\n\tneptun_mb\n\tsdusb")
f.write_text(s)
dst=root/"firmware/application/external/neptun_mb"
dst.mkdir(exist_ok=False)
for name in ("main.cpp","ui_neptun_mb.cpp","ui_neptun_mb.hpp","neptun_mb_core.hpp"):
  (dst/name).write_bytes((Path("neptun_hackrf_a02/src")/name).read_bytes())
assert f.read_text().count("\tneptun_mb\n")==1
print("A02 patched pinned Mayhem checkout, main Spectrum left intact")
