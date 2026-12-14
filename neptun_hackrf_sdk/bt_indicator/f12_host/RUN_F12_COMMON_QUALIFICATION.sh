#!/usr/bin/env bash
# Host-only gates, to run before existing INFRA01 native compilation.
set -euo pipefail
here=$(cd -- "$(dirname -- "$0")" && pwd)
src=${1:-$(dirname "$here")}
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cxx=${CXX:-g++}
"$cxx" --version | head -1
count=0
for v in host ubsan; do
    flags=(-std=c++17 -Wall -Wextra -Werror)
    if [[ $v == host ]]; then flags+=(-O2); else flags+=(-O1 -g -fsanitize=undefined -fno-sanitize-recover=all); fi
    for n in time_scope feature_transaction finite_capture ipc_payload native_mailbox target_bridge native_rx_owner event_lifecycle rx_owner_gate unique_owner capture_native display_timing display_view common_meters audio_causal pcm_blocks audio_session stream_core; do
        echo "[TEST] $v $n"
        extra=(); [[ $n != capture_native ]] || extra+=(-DF12_CANDIDATE)
        "$cxx" "${flags[@]}" "${extra[@]}" -I "$src" -I "$src/candidate59" "$here/test_f12_$n.cpp" -o "$work/test"
        case "$n" in
            target_bridge|native_rx_owner|capture_native)
                "$work/test" > "$work/capture.log"
                test "$(sha256sum "$work/capture.log" | cut -d' ' -f1)" = 430b800da14e420fedbf6c457ccb7d3aa47ffeb948afc5a6351253173d0586f6
                echo LEGACY_DIGEST_MATCH;;
            *) "$work/test";;
        esac
        count=$((count+1))
    done
done
printf 'F12_COMMON_HOST_GATES_PASS suites=%s; NATIVE/HARDWARE_NOT_CERTIFIED\n' "$count"
