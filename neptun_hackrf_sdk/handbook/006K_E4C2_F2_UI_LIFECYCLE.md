# 006K — E4C2-F2 explicit UI lifecycle and hardware contract
2026-11-30. F1 run 46459816604 STATIC PASS, hardware operator reports confusing status and checklist mismatch; F1 hardware not qualified. F1 STOP while armed clears flag but leaves CONFIRM text; START after running overwrites status, then sample can overwrite it back; invalid samples after first valid sample leave old values. F2 isolates M0 UI correction; no M4, ABI validator, import validator, firmware QA, toolchain or prior workflow changes.
## UI contract
Menu/title NEPTUN M4 C2F2. START, STOP, EXIT. Status and instruction are derived from one explicit state. All four M4 fields show dashes outside Live. M0 values continue sampling. Buttons moved upwards to fit 240x288 view. M4 STACK FREE = estimated untouched stack bytes, not current SP. Cold boot required before each new run, no earlier RF/baseband app or overlay. Do not test deliberate panic or busy M4.
| State/status | START | STOP |
|---|---|---|
| F2 COLD BOOT ONLY | F2 ARMED if no busy indicators | stays |
| F2 ARMED | F2 WAIT SAMPLE, launch once if no busy indicators | F2 ARM CANCELLED |
| F2 ARM CANCELLED | F2 ARMED if no busy indicators | stays |
| F2 POWER CYCLE FIRST | stays | stays |
| F2 WAIT SAMPLE | stays | F2 STOPPED after stock shutdown |
| F2 SAMPLE OK | stays | F2 STOPPED after stock shutdown |
| F2 TELEMETRY ERROR | stays | stock shutdown if pressed, but operator should power off and terminate test instead |
| F2 STOPPED | stays; no restart | stays |
Busy indications at either start press latch Blocked; not a proof of halt. EXIT destroys view and stops owned M4 once. Valid sample moves Wait to Live; wait timeout 5 seconds, mode change, or invalid sample after Live latches Error and clears M4 fields. No further M4 samples displayed after Error. Stock sync/stop may panic; cannot detect stale but numerically plausible telemetry (no sequence counter). Timing uses MS2ST. 
## Hardware protocol (only after STATIC PASS)
1. Cold power on, Utilities -> NEPTUN M4 C2F2. Expect F2 COLD BOOT ONLY, dashes M4, numbers M0. Photo A.
2. START once -> F2 ARMED (START CONFIRM / STOP CANCEL). STOP -> F2 ARM CANCELLED. STOP again unchanged. Photo B.
3. START -> F2 ARMED; START again -> WAIT SAMPLE transient, then F2 SAMPLE OK within approx 5 s after launch returns. M4 READY 1; CORE >0 <=125320, stack 0..4096 multiple of 4, CPU 0..100. Photo C. If error/panic/blocked on cold boot, stop testing and photograph; power off. Do not force restart.
4. START while live -> unchanged SAMPLE OK; observe 30 s, photo D. No forced failure injection. 
5. STOP -> F2 STOPPED, M4 dashes, M0 numbers. STOP and START again -> unchanged STOPPED. Photo E. EXIT -> menu.
6. Cold power cycle, launch again, obtain SAMPLE OK, photo F. EXIT without STOP -> menu; Stopwatch and MCU Temperature work. No restart without cold power cycle. 
No credit for untested actions. Host test compiles exact embedded FSM, 96 state/event/busy combinations, 8 label checks, 9 sequence steps and 1 action count check (114 total). Does not test UI wiring, M4 timing or hardware. CI pending; only publish PPMA after all existing strict gates. F2 retains F1 import audit unchanged with script mounted separately from candidate source. Record actual results before qualification. 
