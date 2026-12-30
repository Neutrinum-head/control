#!/bin/bash
set -eu
# $1 immutable G05 checkout; $2 candidate checkout; $3 checked CORE headers
base=$(cd "$1" && pwd); lab=$(cd "$2" && pwd); core=$(cd "$3" && pwd)
out=$(mktemp -d)
for variant in A B; do
 root="$base"; [ "$variant" = A ] || root="$lab"
 target="$root/neptun_hackrf_sdk/a08_indicator/a08_target"
 python3 "$target/test_astra_g05_extract.py" "$out/$variant"
 # Same original cassette harness, additionally emitting the G05 1..4 bytes.
 sed 's/if(emit\&\&n>=5)/if(emit\&\&n>=1)/' "$target/test_astra_g05_settle_config.cpp" > "$out/$variant/config.cpp"
 for mode in O2 UBSan; do
 flags=(-O2)
 if [ "$mode" = UBSan ]; then flags=(-O1 -fsanitize=undefined -fno-sanitize-recover=all); fi
 g++ -std=c++17 -Wall -Wextra -Werror -DNEPTUN_INDICATOR_WIRE_V1=1 -I"$target" -I"$core" -I"$root/neptun_hackrf_sdk/p07a" -I"$out/$variant" "${flags[@]}" "$out/$variant/config.cpp" -o "$out/config"
 "$out/config"
 "$out/config" --wire > "$out/$variant-$mode.bin"
 done
done
cmp "$out/A-O2.bin" "$out/B-O2.bin"; cmp "$out/A-O2.bin" "$out/B-UBSan.bin";cmp "$out/A-O2.bin" "$out/A-UBSan.bin"
wc -c "$out/A-O2.bin"; sha256sum "$out/A-O2.bin"
