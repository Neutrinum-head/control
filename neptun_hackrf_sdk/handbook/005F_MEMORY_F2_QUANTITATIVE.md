# NEPTUN SDK HANDBOOK 005F — P06DF2-HW-02 quantitative audit
30.11.2026. Supplements 005E. P06DF2 operator checklist 46/46 PASS; 9 photographs supplied and transcribed. CI 46427589273, source d15ccb3971f6fd7c94f99bbe8d9b63722cc66384. No code change.
## Measurements (bytes)
Photo, CORE, HEAP, TOTAL, FRAGMENTS, BAL, DELTA, MIN, LOWER, UPPER, OWN, CYCLES, ERRORS
1,19520,8280,27800,21,27968,0,27792,19512,19512,0,0,0
2,19520,6224,25744,21,25912,-2056,25736,19512,19512,2048,0,0
3,15416,8280,23696,21,23864,-4104,23688,15408,15408,4096,0,0
4,7216,12368,19584,23,19768,-8200,19584,7208,12368,8192,0,0
5,7216,20568,27784,23,27968,0,19584,7208,20568,0,100,0
6,7216,20568,27784,23,27968,0,19584,7208,20568,0,1000,0
7,7216,20568,27784,23,27968,0,19584,7208,20568,0,464,0
8,7216,20560,27776,24,27968,0,27776,7208,20560,0,0,0
9,7216,20584,27800,21,27968,0,27792,7208,20584,0,0,0
All nine rows checked: TOTAL=C+H; BAL=TOTAL+8F; DELTA=BAL-27968; BAL+OWN+(8 if OWN>0 else 0)=27968. Bounds match source formula. MIN FREE is sampled, resets at BASE. 1564 completed automatic cycles (100+1000+464); 4692 allocation/free pairs and 2802688 cumulative requested bytes inferred from code and displayed counters. Sampled MIN 19584, reserve margin 3200. Absolute BAL 27968 before/after relaunches; no net loss in these sampled states. CORE -12304, HEAP +12304 between photos 1/9. P06D baseline 28904 vs F2 27968, difference 936 bytes in respective measured contexts, not isolated app RAM overhead.
## Guard limitation — open
Final LOWER=7208 < 8192 despite TOTAL 27800 and UPPER 20584. F2 permit() requires lower>=n, so at these snapshots a new 8K request is rejected before allocator. Photo 4 proves first 8K allocation; photos 8/9 prove recovered absolute balance but not live 8K immediately before every exit. Operator checklist reports repeated 8K exit; this is not independently established and conflicts with guard prediction at final sample if state unchanged. Targeted follow-up: BASE then 8K; record ALLOC OK / RESERVE GUARD and OWN. If guard, test 4K then EXIT, relaunch BASE and compare absolute BAL. Do not call guard a leak or allocator failure. No need to modify F2 until observation. Future guard research should distinguish estimated lower bound from actual availability, maintain reserve, no forced exhaustion.
## SHA256 of supplied originals (computed locally)
IMG_20261130_153744_215.jpg 7fa52b7f944289241d2264afa2bee657173e6c0e47485c0d9eec10e1781b6496
IMG_20261130_153825_483.jpg 725821d5b2b5d5daa55bf493b17a1532cb750f1ba970e46f882217bd7e333762
IMG_20261130_153919_396.jpg a1e0a884df3396f7a41a5173790521037ea9ba61121e394a8e3a183c71c417ea
IMG_20261130_154006_885.jpg 0659ba367b4aa18cfc2f4e576f6d1e54696dc54580bf497a7522ac57eeb46785
IMG_20261130_154056_302.jpg 644303311647dcf83bfbe4789bbf681c3cc9a9f53e50198c9b8261d93efd327a
IMG_20261130_154134_458.jpg 2d7518e04f3721645fdc9321fd46f6e3284f1912ded7f12a94cacd8286f3f910
IMG_20261130_154212_164.jpg 05b0f4cc7868c4bafaf0544e543b1456a99e8b90d63f539519cb770202868db2
IMG_20261130_154253_200.jpg 878d5835660d1e67a1d9d306a3c2831540d89b51c5fc8e28a402cbc16ae2f275
IMG_20261130_154343_679.jpg 6180c9cbf05cfd11adc5254370f603bc2966b9e84b6ca9cbb8b67c55e00bbef2
Original images not uploaded to repository. No hardware action by assistant.
