# 010D — NEPTUN: покажчик першоджерел платформи
2026-12-01. Довідкова ревізія, не новий SDK, не реалізація RX. Архітектура 010B, передумови 010C та обов'язкові gates незмінні. Працюємо лише з власними контрольованими лабораторними сигналами та офлайн-даними. Не повторювати кваліфіковані досліди без нової вимоги чи регресії.

## Першоджерела, перевірені у веб-пошуку
- Great Scott Gadgets: https://greatscottgadgets.com/hackrf/ — документація, підтримка, джерела.
- https://hackrf.readthedocs.io/en/latest/hackrf_pro.html — заявлені характеристики Pro.
- https://hackrf.readthedocs.io/en/latest/gateware.html — Standard, Half-precision, Extended-precision; можливості офіційної gateware не є автоматично доступними в Mayhem/PPMA.
- https://hackrf.readthedocs.io/en/stable/hardware_components.html — структурна схема й посилання на datasheet MAX2831, MAX5864, Si5351, RFFC5072, LPC43xx, iCE40 UltraPlus.
- https://github.com/greatscottgadgets/hackrf — hardware, firmware, docs, FPGA source. Не копіювати інструментарій без перевірки наявного.
- https://www.greatscottgadgets.com/sdr/ — навчальний курс SDR Michael Ossmann.
- https://github.com/portapack-mayhem/mayhem-firmware — джерело Mayhem. Для NEPTUN лише pinned commit нижче, а не довільний next.
- https://www.nxp.com/products/LPC4330FET180 — UM10503 rev 2.5 (2019-09-13), datasheet, errata, memory map.
- https://www.latticesemi.com/Products/FPGAandCPLD/iCE40UltraPlus?ActiveTab=Key+Documents — Family Data Sheet, DSP Function Usage Guide.
- https://developer.arm.com/community/arm-community-blogs/b/embedded-and-microcontrollers-blog/posts/signal-processing-capabilities-of-cortex-m-devices — Cortex-M DSP/FPU.
- https://arm-software.github.io/CMSIS-DSP/latest/ — library documentation, examples; not a dependency authorization.
- https://www.chibios.org/dokuwiki/doku.php?id=chibios%3Adocumentation%3Astart — general RTOS reference; modern manuals do not prove behavior of bundled 2.6.8.

## Pinned Mayhem source references
Base https://github.com/portapack-mayhem/mayhem-firmware/tree/834076356ef40c1cd5160a920ce6d912e83db427 (n_261104 PRALINE). The following exact files were read in this review:
- AGENT.md (6088b2c1c1f6262f240273f9076e3d2fa89279de) — developer rules, M0 UI/M4 baseband, limited resources, physical validation. No upstream PR or issue submission.
- firmware/application/external/readme.md (5154c7dac0fdd8bc8585efd4b081f87bce3ef26e) — official external-app developer guide, flash tiers, packaging, source organization.
- firmware/application/ui/external/readme.md (0d7a84abeff6507dd0de4a31d8d231009ee439e6) — reusable UI widget organization and placement.
- firmware/chibios-portapack/boards/PORTAPACK_APPLICATION/fpga_bridge.h (f19ff4807a4a547314f36ac994bffb2eddeef4c6) — standard gateware interface description. Comments identify earlier erroneous register assumptions; do not infer capability from obsolete map or bypass qualified APIs. Actual loaded bitstream identity/runtime configuration not checked by this review.
- firmware/common/dsp_types.hpp (a4a5208a2359125e0cafcd6ebed07d4f0e0674fd) — typed DSP buffers C8/C16/C32/real. Type presence is not proof of supported RF format.
- firmware/common/dsp_fft.hpp (2fade8688038db999f6131e103de9fef63f8e07f) — existing numerical FFT primitives, includes a table limit K_max=8 for the inspected FFT path. Not evidence all possible FFT sizes or implementations share that limit.
- firmware/test/baseband/dsp_fft_test.cpp (d0e173b7fa77b82bc9ac8b0783feacd54c81f16b) — existing numerical tests; not run here.
- firmware/chibios/os/ports/common/ARMCMx/CMSIS/readme.txt (6e2172455985555db569a8f8ff849a652293a200) — explicitly partial CMSIS bundle. Tree contains arm_math.h and core_cm4_simd.h; linkable full CMSIS-DSP library not established.
- firmware/chibios/os/kernel/include/ch.h (d3439e3b5fae8e07b33970f6d60bae3b20eb671a) — CH_KERNEL_VERSION 2.6.8.
- firmware/chibios/os/ports/GCC/ARMCMx/rules.cmake (efaa164f2b5433bba5bb836dc78507cbe82e3f87) — PRALINE M4 code 65536 B, M4 RAM 131072 B, FPU options conditional. Nominal RAM region is not free heap; actual compile flags and disassembly still to qualify.
- firmware/application/clock_manager.hpp (caa6edab2b629b0bd30cf070e59b9f23871c4fc1) — PRALINE resampling state declaration, not runtime evidence.

## Five review directions — no redundant labs
1. FPGA: vendor feature matrix versus pinned Mayhem source; Standard interface documented in pinned source. Alternative gateware configurations and actual hardware runtime use are not established. No bitstream modifications.
2. I/Q format: distinguish physical interface and numerical buffer types. C8 is the established format in prior NEPTUN offline work. C16/C32 declarations alone do not establish physical input formats or effective precision.
3. DSP: existing qualified P07A FFT/IPC and upstream unit-test references first. Assess additional mathematical functions using offline reference vectors; avoid new dependencies unless justified. FPU performance requires actual qualified build evidence, not CPU marketing.
4. Memory/DMA: reuse 010C and P06 findings; actual runtime resource and termination safety remain unqualified for new physical input. Do not treat nominal SRAM as heap or re-run P06 merely to reconfirm archived facts.
5. Benchmark: compare identical synthetic or user-supplied laboratory files, same normalization and numerical criteria; record execution time, error, memory and build identity; host results do not prove target performance. Existing P07A and A03-F2 tests are baseline. No benchmark numbers invented or measured in this review.

## Source precedence
Hardware possibility -> vendor documentation; implemented interface -> exact pinned source; PPMA availability -> actual P01 ELF, unchanged release gates; runtime behavior -> scoped physical tests. Record file/revision, claim, limitations and evidence level in each engineering decision. No redundant SDK copies, no source or firmware changes, no upstream submissions, no new CI. This is a source index and preliminary capability classification, not a complete validated API manual.
