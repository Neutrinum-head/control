# NEPTUN SDK HANDBOOK 005G — P06DF2-HW-03 guard follow-up
30.11.2026. Supplements 005E/F; previous source and gates unchanged.
Operator reported completing remaining follow-up steps; two supplied photographs show live 8K allocation and settled BASE respectively.
## Measurements (bytes)
State, CORE, HEAP, TOTAL, FRAGMENTS, BAL, DELTA, MIN, LOWER, UPPER, OWN, CYCLES, ERRORS
ALLOC OK,11864,7720,19584,23,19768,-8200,19576,11856,11856,8192,0,0
BASE OK,11864,15904,27768,25,27968,0,27760,11856,15904,0,0,0
Both TOTAL=C+H and BAL=TOTAL+8F verified. BAL+OWN+8 (if live block) =27968. Difference after exit/relaunch: CORE unchanged, HEAP +8184, free fragment count +2, corrected free balance +8200, own -8192. Absolute settled balance matches all six earlier free states. No net loss detected. Overall minimum sampled free =19576, margin above 16384 reserve =3192. 11 photos across both sessions, 1564 completed automatic cycles, 4692 automatic allocation/free pairs, no observed errors. Prior 46/46 protocol remains PASS; additional photographic observation not a separate numerical checklist count.
## Guard interpretation
Repeat 8192 B allocation PASS in current state (ALLOC OK, OWN 8192); exit/reopen balance recovery PASS. Earlier state in 005F had CORE=7216 and LOWER=7208. Current photos show CORE=11864 and LOWER=11856 (4648 greater). These are different allocator states. The earlier predicted pre-allocation guard refusal with unchanged LOWER=7208 remains untested; no pre-request snapshot was supplied for the new allocation. Do not infer exact reason for the changed state, actual maximum heap fragment, or universal 8K availability. Current guard is operating conservatively as designed. Do not change reserve or F2 for this finding. Retain conditional large-block availability as documented constraint; further targeted fragmentation tests optional, not a blocker for completing scoped M0 qualification. Next P06-E M4 memory research, read-only first.
## Source evidence
SHA256 computed directly from supplied files in current session:
IMG_20261130_155208_516.jpg (986128 B) bd66b52c051dba8424d58ca1b35b2f7e82473cdc854a8f73755b466afa2b6214
IMG_20261130_155300_679.jpg (968309 B) 519f1961de073701a5bea2669b2ebea7740ee52cfc25112cae675ae2c0a84dc7
Images not uploaded to repository. No build or hardware operation by assistant. Existing F2 candidate source ba36139547dcdb23ddc53704aec2a0efd748a8d9; CI 46427589273; P04 unchanged.
