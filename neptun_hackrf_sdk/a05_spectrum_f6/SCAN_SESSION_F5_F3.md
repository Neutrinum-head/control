# F6-F5-F3: persistent RX session contract (not yet activated)

Baseline: F6-F5-F2, 0577c7f / CI 47855661822 STATIC PASS, 62088 B PPMA; M0 39168 B, M4 22916 B, static M4 RAM 53784 B. Hardware not tested. F4 measured ~555.5 MHz/s, 26.99 ms/tile.

Pinned upstream Mayhem 834076356ef40c1cd5160a920ce6d912e83db427:
- firmware/baseband/baseband_dma.cpp: four linked 2048-C8 DMA blocks, next LLI identifies completed block, interrupt wakes receiver.
- firmware/baseband/baseband_thread.cpp: 8192 complex samples (16384 B) allocated from heap plus 4096-byte working area.
- firmware/baseband/spec_an_engine.cpp: receive thread copies into two immutable slots, FFT event thread consumes, M0 retunes on CAPTURED, bounded backpressure.
- firmware/common/gpdma.hpp: channel enable/disable and LLI readback.

Do not import stock receiver wholesale: current nominal M4 CORE headroom over minimum is 11752 B; stock raw ring alone is 16384 B, before working area. Nominal RAM is not a proof of runtime heap/stack or DMA bus reachability. Candidate memory direction: use compact raw ring with separate immutable slots or reclaim workspace; measure overrun and copy consistency with real DMA position/monotonic transfer evidence before activation. Never loop descriptors directly into FFT-owned slots.

Implemented pure event-serialized session contract in scan_session_f5_f3.hpp, tested by CI separately. It permits next-tile capture during previous DSP after final capture and explicit retune+settle qualification, two immutable slots, ordered blocks and one unacknowledged result, backpressure, epoch and sequence checks, STOP drain of outstanding copy/DSP and five independent physical observations before release. No hardware claims in the value type. Sticky fault requires controlled recovery.

Integration still required:
1. M4 session ownership separate from per-tile completion. Existing rx_result quiescent statuses and physical_lifecycle.confirm must NOT be used to claim hardware quiet while a ring is running.
2. Separate session START/STOP acknowledgements, monotonic epoch plus tile IDs, explicit RF grant after model readback, discard all DMA data overlapping retune/settle, validate copy against actual ring producer position and elapsed time. If copy is incoherent, drop/retry; never publish uncertain I/Q.
3. High-priority RX producer, lower-priority bounded DSP worker, M0 consumes result and ACKs before reuse; independent timeout/error paths, stop-and-join both workers, disable SGPIO, retire DMA callbacks, verify hardware readback before RF release. No CSV RPC until STOP ACK.
4. Preserve original finite path for narrow/CAL/CSV and rollback while qualifying continuous wide LIVE. All FFT/AVG/window choices preserved; single block FFT256/AVG1 is the main speed test.
5. Instrument retune/settle/DMA/FFT/IPC, actual segment period and drops. Hardware: 10 start/stop, 600s, loss/reorder/full queue and frequency boundary tests, amplitude and frequency comparison, SWT/RATE at identical settings. Goal 1500 MHz/s, not yet measured.

F3 contract-only change does not activate continuous DMA or alter app sources/loader/common CORE/physical limits. Do not present a newly built artifact as continuous RX. Preserve F2 artifact for bench and F4 hardware baseline. Next implementation gate: adapter and session STOP proof, then ARM stack/heap/RAM and hardware qualification.
