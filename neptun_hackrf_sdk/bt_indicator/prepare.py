#!/usr/bin/env python3
"""Install only BT target files after exact qualified F7-F3 preparation."""
from pathlib import Path
import shutil
sdk=Path(__file__).resolve().parent
root=sdk.parent
m0=Path("mayhem/firmware/application/external/neptun_ui_lab")
m4=Path("mayhem/firmware/baseband")
assert (m0/"main.cpp").read_bytes()==(root/"a04_f7_f3/main.cpp").read_bytes()
assert (m4/"proc_neptun_memory.cpp").read_bytes()==(root/"a04_f7_target/proc_neptun_memory.cpp").read_bytes()
for name in ("main.cpp","bt_wire.hpp","mod_view.hpp"):
    shutil.copyfile(sdk/name,m0/name)
for name in ("proc_neptun_memory.cpp","bt_wire.hpp","capture_bt.hpp","ble_sync.hpp","iq_energy.hpp","mod_view.hpp"):
    shutil.copyfile(sdk/name,m4/name)
print("BT04A NATIVE M0/M4 PREPARED; OWNED FINITE RX")
