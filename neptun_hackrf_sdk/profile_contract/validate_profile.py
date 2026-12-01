#!/usr/bin/env python3
"""Offline NEPTUN profile validation. No device or receiver access."""
import argparse
import json
from pathlib import Path

UINT64_MAX = (1 << 64) - 1


def unique_object(pairs):
    obj = {}
    for key, value in pairs:
        if key in obj:
            raise ValueError(f'duplicate key: {key}')
        obj[key] = value
    return obj


def invalid_constant(value):
    raise ValueError(f'invalid JSON constant: {value}')


def name(value, path):
    if not isinstance(value, str) or not value.strip():
        raise ValueError(f'{path}: expected nonempty name')
    value.encode('utf-8', errors='strict')
    if any(ord(c) < 32 or ord(c) == 127 for c in value):
        raise ValueError(f'{path}: control character in name')


def frequency(value, path):
    if type(value) is not int or not 0 <= value <= UINT64_MAX:
        raise ValueError(f'{path}: expected unsigned 64-bit integer Hz')


def validate(obj):
    if not isinstance(obj, dict) or set(obj) != {'name', 'bands'}:
        raise ValueError('profile: expected exactly name and bands')
    name(obj['name'], 'name')
    bands = obj['bands']
    if not isinstance(bands, list) or not bands:
        raise ValueError('bands: expected nonempty ordered array')
    for i, band in enumerate(bands):
        path = f'bands[{i}]'
        if not isinstance(band, dict) or set(band) != {'name', 'start_hz', 'stop_hz'}:
            raise ValueError(f'{path}: expected exactly name, start_hz, stop_hz')
        name(band['name'], f'{path}.name')
        frequency(band['start_hz'], f'{path}.start_hz')
        frequency(band['stop_hz'], f'{path}.stop_hz')
        if band['start_hz'] >= band['stop_hz']:
            raise ValueError(f'{path}: start_hz must be less than stop_hz')
    return obj


def parse(data):
    return validate(json.loads(data.decode('utf-8', errors='strict'),
                               object_pairs_hook=unique_object,
                               parse_constant=invalid_constant))


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('profile', type=Path)
    args = cli.parse_args()
    try:
        obj = parse(args.profile.read_bytes())
    except (OSError, ValueError, RecursionError) as exc:
        print(f'PROFILE INVALID: {exc}')
        return 1
    print(f'PROFILE FORMAT PASS: {len(obj["bands"])} named intervals')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
