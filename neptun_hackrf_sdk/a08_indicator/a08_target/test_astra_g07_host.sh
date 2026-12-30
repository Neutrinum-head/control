#!/bin/bash
# Exact production headers HOST and UBSan next to dedicated time and byte-stream tests.
set -euo pipefail
root=$(cd "$1" && pwd); target="$root/neptun_hackrf_sdk/a08_indicator/a08_target"; core=$(cd "$2" && pwd); tmp=$(mktemp -d)
python3 "$target/test_astra_g05_extract.py" "$tmp"
# Actual range source must write only the two exact Hz endpoints and separator.
python3 - "$target" <<'PYR'
from pathlib import Path
import sys
s=(Path(sys.argv[1])/'native_root.cpp').read_text()
a=s.index('char range[21]');b=s.index('auto& state=runtime_[j];state.guard.level',a)
r=s[a:b]
assert r.count('pe::append_rf_hz(')==2 and "='~'" not in r and "*end++='-';" in r
assert 'pe::append_rf_hz(end,e.settings.range.start);' in r and 'pe::append_rf_hz(end,e.settings.range.stop);' in r
PYR
python3 "$target/test_astra_g07_timing.py" "$target"
for mode in HOST UBSan; do
 f=(-O2); if [ "$mode" = UBSan ]; then f=(-O1 -fsanitize=undefined -fno-sanitize-recover=all); fi
 for name in test_rx_cycle test_rx_mailbox test_scan_release test_session_gate test_astra_g01 test_astra_g02_repeat_ui test_astra_g03_ui_mock_counts test_astra_g07_ui test_astra_g07_config test_astra_g05_compact_text test_zero_universal test_profile_text; do
   g++ -std=c++17 -Wall -Wextra -Werror -DNEPTUN_INDICATOR_WIRE_V1=1 -DNEPTUN_REPEAT_CANDIDATE=1 -I"$target" -I"$core" -I"$root/neptun_hackrf_sdk/p07a" -I"$tmp" "${f[@]}" "$target/$name.cpp" -o "$tmp/test"
   "$tmp/test"
   echo "PASS $name $mode"
 done
done
# Compare every previously valid serialized profile+global byte (both modes)
# using an immutable G06B checkout supplied by the workflow.
if [ "$#" = 3 ]; then
 base=$(cd "$3" && pwd)
 bt="$base/neptun_hackrf_sdk/a08_indicator/a08_target"
 mkdir -p "$tmp/base"
 python3 "$bt/test_astra_g05_extract.py" "$tmp/base"
 sed 's/if(emit\&\&n>=5)/if(emit\&\&n>=1)/' "$bt/test_astra_g05_settle_config.cpp" > "$tmp/base/config.cpp"
 for mode in HOST UBSan; do
   f=(-O2); if [ "$mode" = UBSan ]; then f=(-O1 -fsanitize=undefined -fno-sanitize-recover=all); fi
   g++ -std=c++17 -Wall -Wextra -Werror -DNEPTUN_INDICATOR_WIRE_V1=1 -I"$bt" -I"$core" -I"$base/neptun_hackrf_sdk/p07a" -I"$tmp/base" "${f[@]}" "$tmp/base/config.cpp" -o "$tmp/basewire"
   g++ -std=c++17 -Wall -Wextra -Werror -DNEPTUN_INDICATOR_WIRE_V1=1 -I"$target" -I"$core" -I"$root/neptun_hackrf_sdk/p07a" -I"$tmp" "${f[@]}" "$target/test_astra_g07_config.cpp" -o "$tmp/g07wire"
   "$tmp/basewire" --wire > "$tmp/base-$mode.bin"; "$tmp/g07wire" --wire > "$tmp/g07-$mode.bin"
   cmp "$tmp/base-$mode.bin" "$tmp/g07-$mode.bin"; test "$(wc -c < "$tmp/g07-$mode.bin")" = 378400
 done
 cmp "$tmp/g07-HOST.bin" "$tmp/g07-UBSan.bin"; sha256sum "$tmp/g07-HOST.bin"
 echo G07_PRIOR_200_SETTINGS_WIRE_IDENTICAL
fi
