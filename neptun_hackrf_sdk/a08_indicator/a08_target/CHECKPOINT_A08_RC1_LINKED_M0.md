# A08 linked M0 checkpoint — 2026-12-04
Source d348f4365a438fc15d056a10ac2c953f2a901adb
CI 47381213834, source 145209534322 PASS, native 145209807878 PASS.
PRELINK_PASS; LINKED_ROOT_OBJECT_MATCH; M0_STATIC_PASS; P05 firmware QA step PASS.
Actual linked M0 15436 B / 32768 B, reserve 17332 B. Evidence artifact 15863638759, 1477414 bytes.
No new toolchain, no CORE edit. No physical test. No installable RC1 distributed.
Next partial integration: session_gate.hpp fixed-size resource coordination for the existing lab interfaces; host test includes stale epoch, partial start, independent quiet/retirement and 1000 restart cycles.
Physical adapter and owner evidence remain unimplemented: actual RX/IPC activation, clock qualification, AUDIO codec/physical quiet; session gate is not proof of hardware ownership. Full combined release is blocked until all these and remaining UI/library requirements are resolved.
Rollback reference d348f4365a438fc15d056a10ac2c953f2a901adb.
