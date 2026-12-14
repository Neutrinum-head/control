#!/usr/bin/env python3
"""Fail-closed integrity checks for the pinned F12 static-audit candidate.
This gate supplements, never replaces, the complete native CI qualification.
No runtime or hardware certification is inferred from these reports.
"""
import hashlib
import json
import struct
from pathlib import Path

PHYSICAL, M0_MAX, RESERVE, HEAP_MIN = 65536, 32768, 2048, 65536

def need(ok, why):
    if not ok:
        raise ValueError(why)

def digest(data):
    return hashlib.sha256(data).hexdigest()

def load(path):
    return json.loads(path.read_text(encoding='utf-8'))

def reports(combined, final, stack):
    need(combined['status'] == 'E4C2_COMBINED_STATIC_PASS', 'stock combined gate')
    need(final['status'] == 'F12_NATIVE_EXTRA_STATIC_PASS', 'F12 final gate')
    need(stack['status'] == 'INDIVIDUAL_FRAME_AND_CODE_PROBE_PASS', 'stack gate')
    need(combined['candidate_tu_abi'] == combined['abi']['entries'] == 393, 'ABI')
    need(combined['regression_apps'] == 5, 'stock regression apps')
    need(len(combined['negative_fixtures']) >= 12 and all(x['status'] == 'REJECTED' for x in combined['negative_fixtures']), 'negative controls')
    c, b, l = combined['combined'], final['budget'], final['layout']
    need(l['status'] == 'STATIC_LINK_ADDRESS_PASS; RUNTIME_NOT_TESTED', 'mailbox layout status')
    need(l['size'] == 272 and l['address'] % 8 == 0 and l['protected_extents'] > 0, 'mailbox geometry')
    need(l['M4']['bss'][0] <= l['address'] and l['address'] + 272 <= l['M4']['bss'][1], 'mailbox BSS extent')
    need(l['M4']['nominal_heap'] == combined['m4_nominal_core'] and l['M4']['nominal_heap'] >= HEAP_MIN, 'M4 heap reserve')
    for k in ('m0_bytes','m4_bytes','ppma_bytes'):
        need(type(c[k]) is int and c[k] > 0 and c[k] % 4 == 0 and c[k] == b[k], 'report disagreement: '+k)
    need(c['m0_bytes'] <= M0_MAX, 'M0 ceiling')
    need(c['ppma_bytes'] == c['m0_bytes'] + c['m4_bytes'] + 4, 'combined geometry')
    need(b['reserve'] == PHYSICAL - c['ppma_bytes'] and b['reserve'] >= RESERVE, 'combined reserve')
    need(c['sha256'] == b['ppma_sha256'] and len(c['sha256']) == 64, 'report hash disagreement')
    return b

def image(b, nme2, c):
    need(84 <= len(b) <= PHYSICAL and len(b) % 4 == 0, 'image size')
    need(len(b) == c['ppma_bytes'] == c['m0_bytes'] + c['m4_bytes'] + 4, 'image geometry')
    need(digest(b) == c['sha256'], 'image SHA-256')
    need(sum(x[0] for x in struct.iter_unpack('<I', b)) % (1 << 32) == 0, 'image checksum')
    need(struct.unpack_from('<II', b, 8) == (3, 0xf30eccf7), 'SDK header')
    need(b[76:80] == b'NME2' and struct.unpack_from('<I', b, 80)[0] == c['m0_bytes'], 'M4 tag/offset')
    need(len(nme2) == c['m4_bytes'] and b[c['m0_bytes']:-4] == nme2, 'M4 binary identity')

def elfs(m0, m4, layout):
    need(digest(m0) == layout['m0_sha256'], 'M0 ELF identity')
    need(digest(m4) == layout['m4_sha256'], 'M4 ELF identity')

def main():
    import subprocess
    e, sdk = Path('evidence'), Path('mayhem/build/firmware')
    c, f, s = load(e/'E4C2_report.json'), load(e/'f12/final.json'), load(e/'f12/stack.json')
    budget = reports(c, f, s)
    ppma = (sdk/'application/neptun_ui_lab.ppma').read_bytes()
    nme2 = (sdk/'baseband/NME2.bin').read_bytes()
    image(ppma, nme2, c['combined'])
    elfs((sdk/'application/application.elf').read_bytes(), (sdk/'baseband/baseband_neptun_memory.elf').read_bytes(), f['layout'])
    head = subprocess.check_output(['git','rev-parse','HEAD'], text=True).strip()
    need(len(head) == 40, 'source commit identity')
    report = {'status':'F12_HW_AUDIT_STATIC_ADMISSION_PASS', 'hardware':'NOT TESTED', 'scope':'Controlled laboratory audit candidate only; no runtime certification or final release.', 'source_commit':head, 'baseline_static_commit':'02f2848d4f3bbe1ada726a774297000d8759c39d', 'sdk':'5a2d755e436bfb364c1058334e7387ba322cc96a', 'version':'n_261211', 'board':'PRALINE', 'budget':budget, 'layout':f['layout'], 'rollback':'Use last hardware-qualified application; no firmware/FPGA/bootloader changes.'}
    # Admit only after every integrity check; never reuse an old release directory.
    release=Path('release')
    release.mkdir(exist_ok=False)
    name='neptun_bt.ppma'
    (release/name).write_bytes(ppma)
    (release/'SHA256SUMS.txt').write_text(digest(ppma)+'  '+name+'\n', encoding='utf-8')
    (release/'STATUS.txt').write_text('STATIC PASS / HARDWARE NOT TESTED\nControlled laboratory audit candidate only. No production release.\nKeep previous hardware-qualified application for rollback.\n', encoding='utf-8')
    (release/'SDK_TARGET.txt').write_text('VERSION=n_261211\nSDK=5a2d755e436bfb364c1058334e7387ba322cc96a\nHACKRF=3088846ec851347982610c6255da45f237a17b83\nBOARD=PRALINE\nGCC=9.2.1\nVERSION_MD5=0xF30ECCF7\nNEPTUN_COMMIT='+head+'\n', encoding='utf-8')
    payload=json.dumps(report, indent=2, sort_keys=True)+'\n'
    (release/'AUDIT_ADMISSION.json').write_text(payload, encoding='utf-8')
    (e/'F12_HW_AUDIT_ADMISSION.json').write_text(payload, encoding='utf-8')
    print(report['status'], budget['ppma_bytes'], budget['reserve'])

if __name__ == '__main__':
    main()
