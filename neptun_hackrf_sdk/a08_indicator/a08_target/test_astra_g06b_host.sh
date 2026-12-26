#!/bin/bash
# Exact production headers HOST and UBSan next to dedicated time and byte-stream tests.
set -euo pipefail
root=$(cd "$1" && pwd); target="$root/neptun_hackrf_sdk/a08_indicator/a08_target"; core=$(cd "$2" && pwd); tmp=$(mktemp -d)
python3 "$target/test_astra_g05_extract.py" "$tmp"
for mode in HOST UBSan; do
 f=(-O2); if [ "$mode" = UBSan ]; then f=(-O1 -fsanitize=undefined -fno-sanitize-recover=all); fi
 for name in test_rx_cycle test_rx_mailbox test_scan_release test_session_gate test_astra_g01 test_astra_g02_repeat_ui test_astra_g03_ui_mock_counts test_astra_g05_ui test_astra_g05_compact_text test_zero_universal test_profile_text; do
   g++ -std=c++17 -Wall -Wextra -Werror -DNEPTUN_INDICATOR_WIRE_V1=1 -DNEPTUN_REPEAT_CANDIDATE=1 -I"$target" -I"$core" -I"$root/neptun_hackrf_sdk/p07a" -I"$tmp" "${f[@]}" "$target/$name.cpp" -o "$tmp/test"
   "$tmp/test"
   echo "PASS $name $mode"
 done
done
