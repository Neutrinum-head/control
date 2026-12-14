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
assert (m4/"rx_m4_adapter.hpp").read_bytes()==(root/"a04_f6_f2/rx_m4_adapter.hpp").read_bytes()
for name in ("proc_neptun_memory.cpp","bt_wire.hpp","capture_bt.hpp","ble_sync.hpp","iq_energy.hpp","mod_view.hpp","rx_bt_adapter.hpp"):
    shutil.copyfile(sdk/name,m4/name)
# F12 source-local headers; generated address is emitted after early M4 link.
for name in ("f12_time_scope.hpp","f12_feature_transaction.hpp","f12_finite_capture.hpp",
             "f12_capture_observer.hpp","f12_ipc_payload.hpp","f12_native_mailbox.hpp",
             "f12_native_codec.hpp","f12_target_bridge.hpp",
             "f12_rx_owner_gate.hpp","f12_native_rx_owner.hpp",
             "f12_display_timing.hpp","f12_display_view.hpp","f12_stream_wire.hpp"):
    shutil.copyfile(sdk/name,m0/name)
    shutil.copyfile(sdk/name,m4/name)
for name in ("f12_stream_core.hpp","f12_stream_native.hpp","f12_audio_session.hpp","f12_pcm_blocks.hpp","f12_host/f12_audio_causal.hpp"):
    (m4/name).parent.mkdir(parents=True,exist_ok=True)
    shutil.copyfile(sdk/name,m4/name)
print("F12 TARGET SOURCE PREPARED; ADDRESS GENERATION REQUIRED")
