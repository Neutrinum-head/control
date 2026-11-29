# NEPTUN P06-B-F1 — geometry ABI correction
Date: 2026-11-29
Parent: 5ddf50b30579203c7bd518e61d7607376af7c853
Baseline: Mayhem n_261104 / 834076356ef40c1cd5160a920ce6d912e83db427 / PRALINE / GCC 9.2.1.

P06-B: ARM BUILD and scoped IPA PASS; firmware and P04 FAIL (main symbol layout differs). Prior analysis identified Widget::size() retained in main code (+16 bytes). Evidence: https://github.com/Neutrinum-head/control/actions/runs/46295369032 ; archived https://drive.google.com/file/d/1w695kyKA62zdofalDW8ZPplX6H9-tj1T/view.

F1: reuse screen_rect() for bounds and origin; Rect width/height/location inline. Preserve geometry guard, all drawing, selective child redraw, P06B/F3 source, exact cache, P04, firmware/M4 checks. Rename output neptun_graphics_lab_p06b_f1.ppma, menu NEPTUN P06B-F1. No RF, TX, flashing or new dependencies. F1 BUILD/STATIC/HARDWARE not yet verified. Next: read CI; release candidate only on all gates PASS; hardware checks including screen geometry, colors, primitives, zoom, redraw, exit and regression. API preflight proposed, not implemented.
