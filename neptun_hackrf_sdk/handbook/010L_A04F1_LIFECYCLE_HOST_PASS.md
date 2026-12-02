# 010L — A04-F1 lifecycle host contract
2026-12-02. Scope: pure C++17 state value, serialized by one future owner; no physical RX, DMA, RTOS, IPC, hardware or firmware changes. Full integration PRE_CODE_PLAN.json remains unchanged. Host-only subset HOST_PRE_CODE_PLAN.json and dedicated CI added with two source files in commit 6e706a360293022d2aad4617832dab71309c592b.

## Implemented
rx_lifecycle.hpp: Idle/Starting/Running/Stopping/Quiescent/Fault; nonzero strictly increasing session IDs, duplicate STOP accepted without state change, completion requires same session plus four independently supplied completion conditions (worker, peripheral, callbacks, publisher). Fault sticky; no release, restart or EXIT on uncertainty. Default ColdOnly rejects restart even after Quiescent; Qualified policy exercised in host tests only, not authorization for target restart. Contract is a copyable value, not a hardware resource owner, lock, timer, IPC protocol or proof of observations. Future adapter must serialize access and provide genuine completion evidence. Exit permission is not proof M4 image exited; that remains a separate gate.

## Evidence
Local container GCC 14.2.0, C++17 -Wall -Wextra -Werror -pedantic -O2: 671872 checks PASS. Same test with -O1 -g -fsanitize=undefined -fno-sanitize-recover=all: 671872 checks PASS. Counts are assertions, not separate device trials. Includes all 15 incomplete evidence combinations, stale sessions, duplicate STOP, faults in starting/running/stopping, 1000 modeled sessions using Qualified, ID exhaustion and exhaustive traces of length five over ten events for both policies. Local SHA-256:
- rx_lifecycle.hpp 286a674fc559868dfa1bcc6c9f832aba7138e093e6e9dd3378f9dcab04de2463
- test_lifecycle.cpp 331798167d79f54337ba190fd4fda2e8c8b0ed7fb3dd9e769e4127354d71910b
Git tree blob IDs matched locally computed IDs before moving branch. CI https://github.com/Neutrinum-head/control/actions/runs/46916015810 job 143584075827 completed SUCCESS: plan structure PASS, source review PASS for exact host subset, both SHA-256 OK, both test runs 671872 checks PASS. CI preserved A03-F3, P07A, original validator and full plan by diff guard. No full integration scan yet; no ARM compile, link, PPMA or hardware test.

## Next
Review concrete M0/M4 integration boundaries and physical adapter separately under full PRE-CODE plan. Keep A03-F3 qualified rollback and unchanged accepted sources. Do not infer hardware quiescence from host tests. No new general SDK lab. No automatic restart or firmware modification.
