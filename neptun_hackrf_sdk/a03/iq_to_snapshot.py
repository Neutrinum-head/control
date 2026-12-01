#!/usr/bin/env python3
"""Offline, bounded conversion of operator-supplied signed interleaved C8 I/Q recordings.
No radio/device access. Each recording must have explicit matching range metadata.
"""
import argparse
import cmath
import json
import math
from pathlib import Path
import struct

N = 256
MAX_BLOCKS = 4096
MAX_U64 = (1 << 64) - 1

def interval(lo, hi):
    if type(lo) is not int or type(hi) is not int or not 0 <= lo < hi <= MAX_U64:
        raise ValueError("invalid unsigned integer Hz interval")
    return lo, hi

def fft(values):
    a = list(values)
    if len(a) != N:
        raise ValueError("expected 256 samples")
    j = 0
    for i in range(1, N):
        bit = N >> 1
        while j & bit:
            j ^= bit
            bit >>= 1
        j ^= bit
        if i < j:
            a[i], a[j] = a[j], a[i]
    width = 2
    while width <= N:
        step = cmath.exp(-2j * math.pi / width)
        for first in range(0, N, width):
            w = 1+0j
            for i in range(first, first + width//2):
                u, v = a[i], w*a[i+width//2]
                a[i], a[i+width//2] = u+v, u-v
                w *= step
        width *= 2
    return a

def power_bars(stream):
    accum = [0.0] * N
    count = 0
    while count < MAX_BLOCKS:
        raw = stream.read(2*N)
        if not raw:
            break
        if len(raw) != 2*N:
            raise ValueError("partial I/Q block")
        v = struct.unpack("256b256b", raw)
        a = fft(complex(v[i]/128, v[i+1]/128) for i in range(0, 2*N, 2))
        for i in range(N):
            accum[i] += abs(a[(i+N//2)%N]/N)**2
        count += 1
    if not count:
        raise ValueError("empty recording")
    if stream.read(1):
        raise ValueError("recording exceeds bounded 4096 blocks; select a shorter input")
    def quant(p):
        if p <= 1e-8:
            return 0
        if p >= 1:
            return 80
        return max(0, min(80, int(80+10*math.log10(p)+0.5)))
    return bytes(quant(max(accum[2*i], accum[2*i+1])/count) for i in range(128))

def checksum(data):
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & 0xffffffff
    return h

def make_snapshot(profile, records, root):
    bands = profile["bands"]
    if not isinstance(bands, list) or not 1 <= len(bands) <= 8 or len(records) != len(bands):
        raise ValueError("expected one recording per profile band (1..8)")
    out = bytearray(b"NSP1"+bytes([len(bands),0,0,0]))
    for b, r in zip(bands, records):
        lo, hi = interval(b["start_hz"], b["stop_hz"])
        if interval(r["start_hz"],r["stop_hz"]) != (lo, hi):
            raise ValueError("recording interval does not match profile")
        if type(r["sample_rate_hz"]) is not int or r["sample_rate_hz"] != hi-lo:
            raise ValueError("recording sample rate does not match interval width")
        if type(r["center_hz"]) is not int or 2*r["center_hz"] != lo+hi:
            raise ValueError("recording center must match exact interval midpoint")
        with (root / r["file"]).open("rb") as f:
            bars = power_bars(f)
        out.extend(struct.pack("<QQ", lo, hi))
        out.extend(bars)
    out.extend(struct.pack("<I",checksum(out)))
    return bytes(out)

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("profile",type=Path)
    p.add_argument("recordings",type=Path,help="JSON array of explicit C8 file/range/sample-rate/center metadata")
    p.add_argument("output",type=Path)
    a = p.parse_args()
    try:
        data = make_snapshot(json.loads(a.profile.read_text(encoding="utf-8")),
                             json.loads(a.recordings.read_text(encoding="utf-8")), a.recordings.parent)
        with a.output.open("xb") as f:
            f.write(data)
        print("A03 OFFLINE SNAPSHOT:",len(data),"bytes")
    except (OSError, ValueError, KeyError, TypeError) as e:
        p.exit(1,str(e)+"\n")

if __name__ == "__main__":
    main()
