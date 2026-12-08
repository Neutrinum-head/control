# A09 ADAPTIVE INDICATOR PRO — integrated package
Baseline: f76dd0c46ded04f80f00ddc39fca16eab18949d3, HW-01 partial pass; existing 63404-byte PPMA is immutable.
Work branch: work/neptun-indicator-a08-integration. No changes to the stable branch, firmware flash, or unrelated SD data.
One eventual user-facing package, no intermediate hardware release. Required: all agreed features plus source/HOST/UBSan/ARM/PRO-P3 and hardware audit.

## Storage
Production paths /NEPTUN/INDICATOR/GENERAL_{A,B}.BIN and /NEPTUN/INDICATOR/PROFILES/P01..P10_{A,B}.NIP.
Legacy files remain read-only. Latest valid destination wins; otherwise recover legacy into vacant destination, never overwrite two corrupt destination files. Current profile and general wire format unchanged.
Future RF_CAL_{A,B}.BIN: separate versioned calibration record, calibration keys contain frequency, actual gain/amp, sample rate, filter/ENBW and hardware/DSP identity. No dBm claim without traceable input calibration.

## Shared measurement core
Use one receive owner and one data path. Global terminated 50-ohm calibration characterizes receiver noise; never confuse it with environmental noise. No per-channel 50-ohm calibration after replacement. A single explicit calibration session measures multiple qualified configurations; no extrapolation outside supported calibration coverage.
Adaptive reference cells must exclude channel and guards, use qualified actual ENBW, matching gain/rate and fresh capture context; reject insufficient/disagreeing references. The first common estimator is included and tested as a pure model, not yet fed by physical RX.
The next implementation must use the pinned SDK and existing NEPTUN DSP where possible. Distinguish excess total power over noise from SNR. Manual overrides saved per profile; gain changes reset/compensate references rather than create false events.
GUARD: controlled reference learning, explicit freeze, threshold/hysteresis and alarm; do not absorb sustained event into reference. AUTO: robust local noise estimate, explicit uncertainty. MANUAL: dBFS and manual scale. Gain and scale control independent.
LIVE PREVIEW: one RX owner, temporary draft, Apply persists, Cancel retires preview and restores previous settings. No concurrent hardware ownership.
UI: changed segments/digits only, correct repaint after visibility changes. Channel selector and configuration must remain explicit. No stale placeholder version.
PRO: maintain physical 2048 B reserve, measure M0 and M4, reuse existing FPGA decimation, qualify additional hardware modes independently; no flash without approval.
## Current scope
Directory migration and reference-cell estimator are implemented in this change. GLOBAL RF CAL capture/persistence, physical reference-cell acquisition, GUARD/AUTO/AR integration, live preview and repaint remain outstanding. No package is authorized for hardware audit from this foundation alone. Existing HW02 native link failure must be resolved before release; do not relax gates.

## Resource recovery
The A09 branch retires the legacy per-channel CAL accumulator and its editor action. The GLOBAL RF CAL page explicitly reports NOT READY until its real capture/storage path is integrated. Retain MANUAL scale controls, channel diagnostics, IPC qualification and the 2048-byte reserve. A09 CI reports static evidence only; no user-facing PPMA until the agreed integrated scope is complete. Baseline F10 remains available unchanged. First A09 link map: M0 35952, limit 35008, deficit 944 bytes; M4 28476. New image sizes must be measured, not inferred.

## A09 delta rendering
Previous verified CI 48034383086: M0 34928 B, M4 28476 B, reserve 2128 B, internal PPMA 63408 B. Replace text-formatted display state with one compact numerical snapshot and a last-painted snapshot. Paint changed LED cells only; opaque padded glyphs overwrite old digits. Force complete redraw at visibility restoration or parent repaint. Pure pixel/state/format tests are not physical display tests. Keep complete static qualification and no user-facing PPMA until integrated A09 is ready.

## Shared RF observation / spectrum reference
F51 source HOST/UBSan verified 907680 LED cases, native failed because portable meter header was included outside the source-local target_model namespace. Corrected include ownership. Reuse existing SPECTRUM windowed_spectrum.hpp with 256-point FFT, eight windows of the same 2048 IQ samples, caller-supplied transform/workspace. Qualified usable band and guard bins required, density normalized using Hann ENBW. Same-capture identity and exact RF/DSP configuration required for relative display; global terminated calibration and measured gain transfer use the same key, but are not interchangeable. Model rejects mismatched gain, response, epoch, stale and overload. The new reference path is host-only until native DSP integration, measured ENBW/coverage, and memory/time qualification are complete. No claim of real FPGA decimation changes or implemented global calibration persistence.

## Shared accepted moments
The finite native State already computes mean envelope from validated moments. PulseMemory now borrows exactly that scalar from the same accepted transaction after fresh_snapshot validation; no second division/conversion. Legacy/test path retains the independent calculation as an oracle. Check every supported moment count (131071), plus existing 768 transaction comparisons, byte-identical wire, pulse memory, stale/rail/DMA failure handling. No change to acquisition, CORE wire, mathematical definitions or reference eligibility. Measured code size and physical timing pending CI. The spectral reference estimator still requires native integration and qualified usable-band/ENBW data; no extra physical capture is introduced here.
