#!/usr/bin/env python3
"""Install only the A04-F1 M4 candidate after the qualified A03-F3 preparation."""
from pathlib import Path
import subprocess
import shutil

sdk = Path(__file__).resolve().parent
root = Path("mayhem")
bb = root / "firmware/baseband"
assert subprocess.check_output(["git", "-C", str(root), "rev-parse", "HEAD"], text=True).strip() == "834076356ef40c1cd5160a920ce6d912e83db427"
assert (bb / "proc_neptun_memory.cpp").read_bytes() == (sdk.parent / "p07a/proc_neptun_memory.cpp").read_bytes()
for name in ("native_fft.hpp", "spectrum_frame.hpp", "spectrum_wire.hpp"):
    assert (bb / name).read_bytes() == (sdk.parent / "p07a" / name).read_bytes(), name
for name in ("rx_m4_adapter.hpp", "rx_lifecycle.hpp"):
    assert not (bb / name).exists(), name
    shutil.copyfile(sdk / name, bb / name)
shutil.copyfile(sdk / "proc_neptun_memory.cpp", bb / "proc_neptun_memory.cpp")
print("A04-F1 M4 CANDIDATE PREPARED; NO M0 INTEGRATION OR RELEASE")
