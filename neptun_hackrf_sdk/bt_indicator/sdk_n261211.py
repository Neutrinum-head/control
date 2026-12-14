#!/usr/bin/env python3
"""BT-only SDK migration: immutable historical gates, exact target-local overlay."""
import collections, datetime, hashlib, json, pathlib, shlex, shutil, struct, sys

SDK = '5a2d755e436bfb364c1058334e7387ba322cc96a'
ELF = '82f565a05a384fda597adb3fa9f800d7de02cf1ab9eead35aef7fd1382f18dca'
FW = '76a551c685c2c7feabca45f74a8bad502e3c4080442b897ed7b9ed9e2ace6a09'
OFFICIAL = '02a9f38cedcea11d699525880f445c6f709d554cc16f9a8116573bf95e9f7abc'
MAP = '7ba72a453dcc31c593f7f183429aa279b420f40d3372250d4ba0a11050717036'
OLD_ABI = '0e156abdae8afd3a89a64134aa8ac94851e4dcb69c63e4c31dd300b8e0e74db1'
ABI = '4cffc629dd3e4c3a8d621efd9c84f26eed9cc5a0a1a32e350076e8258c0ba9ff'
REF = pathlib.Path('reference')
SOURCE = pathlib.Path('neptun_hackrf_sdk')
OVERLAY = pathlib.Path('sdk261211')
FLAGS = ('-fno-ipa-cp','-fno-ipa-sra','-fno-partial-inlining')
TARGET = '/havoc/firmware/application/external/neptun_ui_lab/main.cpp'
APPS = {
    'font_viewer': '475ba1008fdf4b26161c1b2e24ee45e1ae876ffe46c9a07ed69d87cb98151b95',
    'mcu_temperature': 'c282c0057834112343735eeb28a4b49634695683baff17a3b40bfb97b62ed767',
    'stopwatch': 'c907f40fe640427cc193f2d9da3fcb3d4813c3dfdd420fe7caedbd70b33501b6',
    'calculator': 'ff9903c71e65feccb48e6c9168e50c55e6f00eaa422a528a48ea9e3bae30e106',
    'spec_an': 'b42c2c4850f7aa2b8225b7e17ac1d280afeee1fa7fe25b3713999c38f2872e14',
}

def require(ok, why):
    if not ok:
        raise ValueError(why)

def sha(data):
    return hashlib.sha256(data).hexdigest()

def digest(data):
    return sha(json.dumps(data, sort_keys=True, separators=(',', ':')).encode())

def sum32(data):
    require(len(data) % 4 == 0, 'unaligned checksum input')
    return sum(x[0] for x in struct.iter_unpack('<I', data)) & 0xffffffff

def reconstruct(data):
    require(len(data) == 4194304 and sum32(data) == 0, 'reference firmware geometry/checksum')
    require(data[0xbbb0f:0xbbb1b] == b'Dec 11 2026\0', 'reference build date')
    require(data[0xbbb36:0xbbb3f] == b'16:11:56\0', 'reference build time')
    result = bytearray(data)
    result[0xbbb36:0xbbb3e] = b'00:15:18'
    struct.pack_into('<I', result, len(result)-4, (-sum32(result[:-4])) & 0xffffffff)
    require(sha(result) == OFFICIAL and sum32(result) == 0, 'unexplained firmware difference')
    return bytes(result)

def reference():
    root = REF/'mayhem/build/firmware'
    require(sha((root/'application/application.elf').read_bytes()) == ELF, 'reference ELF')
    require(sha((root/'application/application.map').read_bytes()) == MAP, 'reference MAP')
    data = (root/'portapack-mayhem-firmware.bin').read_bytes()
    require(sha(data) == FW, 'reference firmware hash')
    official = reconstruct(data)
    for name, expected in APPS.items():
        blob = (root/'application'/f'{name}.ppma').read_bytes()
        require(sha(blob) == expected and sum32(blob) == 0, 'official stock PPMA '+name)
        require(struct.unpack_from('<II', blob, 8) == (3, 0xf30eccf7), 'stock PPMA version '+name)
    # Prove that a valid checksum cannot hide an unrelated byte difference.
    for offset in (0, 0x380000, 0xbbb35):
        bad = bytearray(data)
        bad[offset] ^= 1
        struct.pack_into('<I', bad, len(bad)-4, (-sum32(bad[:-4])) & 0xffffffff)
        try:
            reconstruct(bad)
        except ValueError:
            continue
        raise ValueError('negative firmware fixture accepted')
    require(sha(official) == OFFICIAL, 'official identity')
    print('N261211_REFERENCE_PASS: 5/5 stock PPMA; exact official reconstruction; 3/3 negative fixtures; original bytes unchanged')

# Only SDK-specific identity constants change. Historical source files remain immutable.
OLD_ELF = '240e6a878373fa6b747864a62db08d1ea1e4ea0b89260faa9af25987ea4eeeab'
OLD_FW = 'e681dfcd21ae4b9fc48f9c16fa47a08e8371b8a1042e0c9a4ad4513d13dc5c9f'
OLD_SDK = '834076356ef40c1cd5160a920ce6d912e83db427'
PATCHES = {
    'p05/prepare.py': [(OLD_ELF, ELF), (OLD_FW, FW), (OLD_SDK, SDK)],
    'p05/firmware_qa.py': [('0xbdb83','0xbbb0f'),('0xbdbaa','0xbbb36')],
    'p04/validate_m0.py': [(OLD_ELF, ELF), ('0xbdb83','0xbbb0f'), ('0xbdbaa','0xbbb36'), ('0x1021a7a0','0xf30eccf7')],
    'a04_f1/prepare.py': [(OLD_SDK, SDK)],
    'p07a/prepare.py': [('926d389b0f27c0f1204c69333452c852b89eab22','1d120eb20ce84aa957db87dde3d936fcb6765edb')],
    'a04_f4/prepare.py': [('3b90b918e608454332cbb6fd8809384ed5eb23bc','58bb7219aa75f6c2ecb3b4b59ff7763056e4dbb0')],
    'p06e4b/abi_probe.py': [('"id.MAX":125','"id.MAX":133')],
    'p06e4a/validate_m4_baseline.py': [('0x1021a7a0','0xf30eccf7')],
    'p06e4c1/validate_combined.py': [('387','393')],
    'p06e4c2/validate_candidate.py': [('387','393'), (OLD_ABI, ABI)],
    'p06e4c2_f1/prebuild_import_audit.py': [(OLD_ELF, ELF)],
    'p06e4c2_f6_f2/prepare_trace.py': [(
        "assert headers=={'firmware/common/portapack_shared_memory.hpp'},headers",
        """assert headers=={'firmware/common/portapack_shared_memory.hpp','firmware/common/message.hpp'},headers
# SDK n_261211: the additional grep hit is documentation, not a memory access.
for path, expected in (
    ('firmware/common/portapack_shared_memory.hpp','8f5029e23e9a1837e4c17ea3c4a52f1a849f69d1'),
    ('firmware/common/message.hpp','8b5e605097b5745c96087b07b8725eecbf6e44e7')):
    assert subprocess.check_output(['git','-C',str(root),'hash-object',path],text=True).strip()==expected,path
message_hits=[line.split(':',2)[2].strip() for line in result.stdout.splitlines()
              if line.startswith('firmware/common/message.hpp:') and 'bb_data' in line]
assert message_hits==["// receiver noise for the app's encryption, kept up by the image at the start of bb_data"],message_hits
print('N261211_UNION_HEADER_INVENTORY_PASS')""")],
    'a04_f7_diag/stock_link_diag.py': [(OLD_ELF, ELF), ('0xbdb83','0xbbb0f'), ('0xbdbaa','0xbbb36')],
}

def overlay():
    require(not OVERLAY.exists(), 'existing migration overlay')
    OVERLAY.mkdir()
    changed = {path.split('/')[0] for path in PATCHES}
    for path in SOURCE.iterdir():
        dst = OVERLAY/path.name
        if path.name in changed:
            shutil.copytree(path, dst)
        else:
            dst.symlink_to(path.resolve(), target_is_directory=path.is_dir())
    for path, replacements in PATCHES.items():
        p = OVERLAY/path
        before = p.read_bytes()
        content = before.decode()
        for old, new in replacements:
            count = content.count(old)
            require(count == (3 if path == 'p06e4c1/validate_combined.py' and old == '387' else 3 if path == 'p06e4c2/validate_candidate.py' and old == '387' else 1), 'unexpected patch anchor '+path+' '+old)
            content = content.replace(old, new)
        compile(content, str(p), 'exec')
        p.write_bytes(content.encode())
        print(path, sha(before), sha(p.read_bytes()))
    print('N261211_GATE_OVERLAY_READY')

def abi_reference():
    old = json.loads(pathlib.Path('abi_legacy/abi_m0.json').read_text())
    require(len(old)==387 and digest(old)==OLD_ABI, 'legacy ABI manifest')
    require(old==json.loads(pathlib.Path('abi_legacy/abi_m4.json').read_text()), 'legacy M0/M4 ABI mismatch')
    old.update({'id.SubGhzChatPacket':125,'id.HorusPacket':126,'id.HorusRxStatus':127,'id.WSPRPacket':128,'id.WSPRRxStatus':129,'id.WSPRRestart':132,'id.MAX':133})
    require(len(old)==393 and digest(old)==ABI, 'expected new ABI manifest')
    for cpu in ('m0','m4'):
        data=json.loads((pathlib.Path('abi_reference')/f'abi_{cpu}.json').read_text())
        require(data==old, 'new stock compiler ABI differs '+cpu)
    print('N261211_STOCK_ABI_PASS: 393 entries, all legacy fields except MAX unchanged')

def flag_scope(path):
    result=collections.Counter()
    for row in json.loads(path.read_text()):
        args=row.get('arguments')
        if args is None:
            if not any(flag in row['command'] for flag in FLAGS):
                continue
            args=shlex.split(row['command'])
        counts=tuple(args.count(flag) for flag in FLAGS)
        if any(counts):
            require(counts==(1,1,1), 'partial or duplicate IPA flags')
            require('/firmware/application/external/' in row['file'], 'IPA flags outside external apps')
            require(not any(x in args for x in ('-fipa-cp','-fipa-sra','-fpartial-inlining','-flto')), 'conflicting IPA flags')
            result[row['file']]+=1
    return result

def ipa_verify():
    stock=flag_scope(REF/'sdk-evidence/compile_commands.json')
    require(len(stock)==231 and sum(stock.values())==231 and TARGET not in stock, 'stock IPA inventory')
    candidate=flag_scope(pathlib.Path('mayhem/build/compile_commands.json'))
    stock[TARGET]+=1
    require(candidate==stock, 'candidate IPA differs from qualified stock plus one target')
    print('N261211_IPA_SCOPE_PASS: 231 stock TUs + one target')

if __name__ == '__main__':
    require(not sys.flags.optimize and len(sys.argv)==2, 'one mode, assertions enabled')
    {'reference':reference,'overlay':overlay,'abi_reference':abi_reference,'ipa_verify':ipa_verify}[sys.argv[1]]()
