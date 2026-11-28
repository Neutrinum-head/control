#!/usr/bin/env python3
"""Replay P04 against exact historical fixtures; no build, RF or flash access."""
import base64
import hashlib
import json
import pathlib
import struct
import subprocess
import sys

ROOT = pathlib.Path.cwd()
OUT = ROOT / 'p04-evidence'
OUT.mkdir(exist_ok=True)
FIX = ROOT / 'fixtures'
VALIDATOR = pathlib.Path(__file__).with_name('validate_m0.py')
PROBE_B64 = 'AAAIEDkBCBADAAAAoKchEE5FUFRVTiBTREsgUDAzQQAAAAAAAAAAAPAPEAgQCBAIEAgQCBAI8A8AAAAAAAAAAP8HAAAAAAAA/////wAAAAAAAAAAELUEAAtLA2ALS4NiVDAA8J3442wAKwTQIABEMAMiAQCYRwZL4GkjYAAoAdAA8J74IAAQvRgCCBDMNwsAJDgLABC1BAD/99z/IABsIQDwdvggABC9TkVQVFVOIFAwM0EAACMfIXC1ASUGAENgg2CDgQNhQ2HDYQNiQ2IVS4iwA2AUSwJ+AJMUS4pDKkMBkwSrBAACdig2ApMCqAAjD0oQSQDwhPgAmQGaAqswAADwZvgCqADwS/hrRiAAaUYqAACWApMDlQDwYvggAAiwcL3ARhgCCBAIACgA4AAQALMACBCoAAgQN7UEAGwgAPBX+AUAIQD/97X/IAABqQGVAPAu+AGYACgC0ANoW2iYRze9AABTREsgUDAzQQAAAAADABC1BAAIMwNgA0oAIwNJAPA++CAAEL1sAQgQZAEIEAG0AkiERgG8YEcAv62UCAABtAJIhEYBvGBHAL95sQkAAbQCSIRGAbxgRwC/PVAHAAG0AkiERgG8YEcAv/2OCAABtAJIhEYBvGBHAL9lOwgAAbQCSIRGAbxgRwC/vVcIAAG0AkiERgG8YEcAvyGvCAABtAJIhEYBvGBHAL+VuwgAAAAAAAAAAABVAAgQlQAIEIkgCABpwgcAacIHAA0hCAD5KQQA/SAIAPkpBADlPggAacIHAGnCBwB5IAgAhSAIAH0gCAB5IAgAbSAIAI0oCACRJwgAkScIAHEBCBArkpN2'

def checked(folder, name, expected):
    matches = list(folder.rglob(name))
    if len(matches) != 1:
        raise RuntimeError(f'Expected one {name} in {folder}, got {matches}')
    p = matches[0]
    if hashlib.sha256(p.read_bytes()).hexdigest() != expected:
        raise RuntimeError(f'Wrong fixture SHA-256: {p}')
    return p

def main():
    ref = checked(FIX/'p01', 'application.elf', '240e6a878373fa6b747864a62db08d1ea1e4ea0b89260faa9af25987ea4eeeab')
    good = checked(FIX/'p03a', 'application.elf', 'ef1c66fc820ae49307c56f21720a76e3b2fb24120aa2d1ad78feb2a3c7ac9f60')
    bad = checked(FIX/'f2-symbols', 'application.elf', 'a75d088cb922089559f13b93ecfbf0f39cd7f5ddf487a914a8d5e9cd4682ddc1')
    bad_app = checked(FIX/'f2-app', 'neptun_mb_f2.ppma', 'f9255e51a2899392e1f9e1bf0c63c425f1180f9b9e9a94b4f7f8c0f288d6de87')
    p = FIX/'probe.ppma'
    p.write_bytes(base64.b64decode(PROBE_B64, validate=True))
    if hashlib.sha256(p.read_bytes()).hexdigest() != '055bca19222143548302de7234fac17b248078fe77772865a6753a00cf20439e':
        raise RuntimeError('Wrong probe fixture')
    changed = FIX/'changed.ppma'
    x = bytearray(p.read_bytes())
    x[100] ^= 1
    struct.pack_into('<I', x, len(x)-4, (-sum(w[0] for w in struct.iter_unpack('<I', x[:-4]))) & 0xffffffff)
    changed.write_bytes(x)
    cases = [
        ('P03A positive', ref, good, 'neptun_sdk_probe', p, 0, ''),
        ('F2 negative', ref, bad, 'neptun_mb', bad_app, 1, 'main symbol layout differs'),
        ('Wrong baseline', good, good, 'neptun_sdk_probe', p, 1, 'wrong reference ELF hash'),
        ('Modified valid-checksum PPMA', ref, good, 'neptun_sdk_probe', changed, 1, 'PPMA does not match re-exported ELF'),
        ('Missing PPMA', ref, good, 'neptun_sdk_probe', FIX/'not-present.ppma', 1, 'No such file or directory'),
    ]
    results = []
    for name, a, b, app, ppma, expected, reason in cases:
        proc = subprocess.run([sys.executable, str(VALIDATOR), str(a), str(b), app, str(ppma)], text=True, capture_output=True, timeout=120)
        try:
            report = json.loads(proc.stdout)
        except ValueError:
            report = {'status': 'INVALID_REPORT', 'stdout': proc.stdout, 'stderr': proc.stderr}
        ok = proc.returncode == expected and (report.get('status') == 'M0_STATIC_PASS' if expected == 0 else report.get('status') == 'REJECTED' and reason in report.get('reason',''))
        results.append({'name':name,'expected_exit':expected,'exit':proc.returncode,'pass':ok,'report':report})
    result = {'scope':'M0 prototype regression replay only; not M4 or hardware certification','status':'PASS' if all(r['pass'] for r in results) else 'FAIL','tests':results}
    (OUT/'P04_CI_REPLAY.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result,indent=2))
    return 0 if result['status']=='PASS' else 1

if __name__=='__main__':
    try:
        sys.exit(main())
    except Exception as e:
        (OUT/'P04_CI_BLOCKED.json').write_text(json.dumps({'status':'BLOCKED','reason':str(e)},indent=2)+'\n')
        raise
