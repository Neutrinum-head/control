#!/usr/bin/env python3
"""SPECTRUM-only SDK adaptation. Runtime copies of existing qualified gates.
Protected sources, runtime C++, firmware loader, toolchain and limits unchanged.
"""
from pathlib import Path
import datetime, hashlib, json, shlex, shutil, struct, subprocess, sys
ROOT=Path.cwd()
SDK=ROOT/'neptun_hackrf_sdk'
WORK=ROOT/'migration_sdk'
UP=ROOT/'mayhem'
REF=ROOT/'reference'
EV=ROOT/'evidence'
PIN='5a2d755e436bfb364c1058334e7387ba322cc96a'
SUB='3088846ec851347982610c6255da45f237a17b83'
OLDPIN='834076356ef40c1cd5160a920ce6d912e83db427'
OLD_ELF='240e6a878373fa6b747864a62db08d1ea1e4ea0b89260faa9af25987ea4eeeab'
OLD_BIN='e681dfcd21ae4b9fc48f9c16fa47a08e8371b8a1042e0c9a4ad4513d13dc5c9f'
OLD_ABI='0e156abdae8afd3a89a64134aa8ac94851e4dcb69c63e4c31dd300b8e0e74db1'
ELF='504df8b8fe0fa18d6144abc65b177ca1af34e1b7797359b942e40bff3d2a3f98'
BIN='48a5990a3572fb4c8fcb46e065102bcce2370d0139ce8f599aa529d98a41a9e6'
ABI='4cffc629dd3e4c3a8d621efd9c84f26eed9cc5a0a1a32e350076e8258c0ba9ff'
NORMAL='d2f8296782e651a333da9358b533d1df3d453a01860250c2a66210b0e05bb1e8'
FLAGS=('-fno-ipa-cp','-fno-ipa-sra','-fno-partial-inlining')
NEW_IDS={'id.SubGhzChatPacket':125,'id.HorusPacket':126,'id.HorusRxStatus':127,'id.WSPRPacket':128,'id.WSPRRxStatus':129,'id.WSPRRestart':132}
def req(ok,msg):
    if not ok: raise ValueError(msg)
def sha(b):return hashlib.sha256(b).hexdigest()
def digest(p):return sha(p.read_bytes())
def git(p,*args):return subprocess.check_output(['git','-C',str(p),*args],text=True).strip()
def patch(p,a,b,n=1):
    s=p.read_text()
    req(s.count(a)==n,'unexpected patch anchor '+str(p)+': '+a)
    p.write_text(s.replace(a,b))
def unique(root,name):
    p=list(root.rglob(name));req(len(p)==1,'missing/ambiguous '+name);return p[0]
def prepare():
    req(git(UP,'rev-parse','HEAD')==PIN and git(UP/'hackrf','rev-parse','HEAD')==SUB,'SDK pin')
    req(not git(UP,'status','--porcelain'),'stock checkout dirty')
    req(not WORK.exists() and not (ROOT/'abi_reference').exists(),'migration workspace exists')
    req(digest(REF/'TARGET.json')=='a194672c681ec1c8db7062552ff2872a1b8e270712cbf46897ee8e9170ed57db','reference target manifest')
    t=json.loads((REF/'TARGET.json').read_text())
    req((t['sdk'],t['commit'],t['hackrf'],t['board'],t['gcc'],t['version_md5'],t['abi_entries'],t['abi_manifest_sha256'])==('n_261211',PIN,SUB,'PRALINE','9.2.1','0xf30eccf7',393,ABI),'target mismatch')
    for f,h in t['stock_files'].items():req(digest(REF/'mayhem/build/firmware'/f)==h,'stock hash '+f)
    req(digest(REF/'mayhem/build/compile_commands.json')=='8fd01531265b96826742543bd616610454e24141c8be85d20177b9c304845e3c','reference compiler commands')
    req(digest(REF/'mayhem/build/firmware/application/application.elf')==ELF and digest(REF/'mayhem/build/firmware/portapack-mayhem-firmware.bin')==BIN,'reference binary identity')
    b=(REF/'mayhem/build/firmware/portapack-mayhem-firmware.bin').read_bytes()
    req(len(b)==4194304 and sum(x[0] for x in struct.iter_unpack('<I',b))%2**32==0,'stock firmware checksum')
    n=bytearray(b)
    for o,z,f in ((0xbbb0f,11,'%b %d %Y'),(0xbbb36,8,'%H:%M:%S')):
        req(b[o+z]==0,'build stamp terminator')
        datetime.datetime.strptime(b[o:o+z].decode('ascii'),f)
        n[o:o+z]=bytes(z)
    n[-4:]=bytes(4)
    req(sha(n)==NORMAL==t['actual_normalized_sha256'],'official normalized reference')
    for name in ('calculator','font_viewer','mcu_temperature','stopwatch','spec_an'):
        data=(REF/'mayhem/build/firmware/application'/f'{name}.ppma').read_bytes()
        req(84<=len(data)<=65536 and len(data)%4==0 and struct.unpack_from('<II',data,8)==(3,0xf30eccf7) and sum(x[0] for x in struct.iter_unpack('<I',data))%2**32==0,'stock PPMA '+name)
    sys.path.insert(0,str(SDK/'p06e4c1'))
    import validate_combined as prior
    old=prior.abi_evidence(ROOT/'abi_reference_old')
    req(old['manifest_sha256']==OLD_ABI,'legacy ABI digest')
    fresh=REF/'abi_reference'
    rep=json.loads((fresh/'E4B_report.json').read_text())
    req(rep['status']=='E4B_ABI_BASELINE_PASS' and rep['fields_compared']==393 and rep['negative_fixtures']==12 and rep['shared_size']==6728 and rep['shared_alignment']==8,'new ABI report')
    rows=[]
    for core in ('m0','m4'):
        a=json.loads(unique(ROOT/'abi_reference_old',f'abi_{core}.json').read_text())
        b=json.loads((fresh/f'abi_{core}.json').read_text())
        raw=(fresh/f'abi_{core}.bin').read_bytes()
        obj=prior.arm.ELF(fresh/f'abi_{core}.o')
        req(len(a)==387 and len(b)==393 and len(raw)==393*4 and tuple(b.values())==struct.unpack('<'+'I'*393,raw) and obj.sec('.neptun_abi')[1]==raw,'ABI object/table')
        expected=dict(a);expected['id.MAX']=133;expected.update(NEW_IDS)
        req(b==expected,'unexpected ABI delta '+core)
        rows.append(b)
    req(rows[0]==rows[1] and sha(json.dumps(rows[0],sort_keys=True,separators=(',',':')).encode())==ABI,'stock ABI identity')
    shutil.copytree(fresh,ROOT/'abi_reference')
    # Copy existing Python helpers only into this ephemeral build workspace.
    # No new compiler, libraries, or modifications of protected historical gates.
    WORK.mkdir()
    for d in ('p04','p05','p06e4a','p06e4b','p06e4c1','p06e4c2_f1','p06e4c2_f3','a05_spectrum_f6','a04_f1','a04_f4','p07a'):
        (WORK/d).mkdir()
        for p in (SDK/d).glob('*.py'):shutil.copy2(p,WORK/d/p.name)
    patch(WORK/'p06e4b/abi_probe.py','"id.MAX":125','"id.MAX":133')
    patch(WORK/'p06e4c1/validate_combined.py','387','393',3)
    patch(WORK/'p06e4a/validate_m4_baseline.py','version==0x1021a7a0','version==0xf30eccf7')
    patch(WORK/'p04/validate_m0.py','0x1021a7a0','0xf30eccf7')
    for p in (WORK/'p04/validate_m0.py',WORK/'p05/firmware_qa.py'):
        patch(p,'0xbdb83','0xbbb0f');patch(p,'0xbdbaa','0xbbb36')
    for p in (WORK/'p04/validate_m0.py',WORK/'p06e4c2_f1/prebuild_import_audit.py',WORK/'p05/prepare.py'):patch(p,OLD_ELF,ELF)
    patch(WORK/'p05/prepare.py',OLD_BIN,BIN)
    patch(WORK/'p05/prepare.py',OLDPIN,PIN)
    patch(WORK/'a04_f1/prepare.py',OLDPIN,PIN)
    patch(WORK/'a04_f1/prepare.py','sdk = Path(__file__).resolve().parent','sdk = Path("neptun_hackrf_sdk/a04_f1").resolve()')
    # n_261211 now configures SGPIO10 as GPIO_OUT/GPIO_OE on PRALINE too.
    # Keep the existing local DISABLE readback and DMA ownership checks.
    patch(WORK/'a04_f4/prepare.py','3b90b918e608454332cbb6fd8809384ed5eb23bc','58bb7219aa75f6c2ecb3b4b59ff7763056e4dbb0')
    patch(WORK/'a04_f4/prepare.py','sdk=Path(__file__).resolve().parent','sdk=Path("neptun_hackrf_sdk/a04_f4").resolve()')
    patch(WORK/'p07a/prepare.py','sdk=Path(__file__).resolve().parent','sdk=Path("neptun_hackrf_sdk/p07a").resolve()')
    # upstream ui_painter.hpp changed copyright comment only; exact new blob pinned
    patch(WORK/'p07a/prepare.py','926d389b0f27c0f1204c69333452c852b89eab22','1d120eb20ce84aa957db87dde3d936fcb6765edb')
    patch(WORK/'a05_spectrum_f6/virtual_layout.py',OLDPIN,PIN)
    p=WORK/'a05_spectrum_f6/validate_virtual_candidate.py'
    patch(p,'387','393',3);patch(p,OLD_ABI,ABI);patch(p,'0x1021a7a0','0xf30eccf7')
    # New upstream assigns the qualified three IPA flags to EXTCPPSRC.
    # Candidate size alternatives append only distinct local flags.
    p=WORK/'a05_spectrum_f6/size_select.py'
    patch(p,'        a.extend(flags)','        flags=tuple(f for f in flags if f not in args)\n        a.extend(flags)')
    s=p.read_text()
    start=s.index('    # Preserve the three qualified IPA flags;')
    end=s.index('if __name__=="__main__":',start)
    s=s[:start]+'''    # Preserve native upstream IPA scope, add only selected target options.
    cm=pathlib.Path("mayhem/firmware/application/external/external.cmake")
    old=cm.read_text()
    token='set_source_files_properties(\\n\\t${EXTCPPSRC}\\n\\tPROPERTIES COMPILE_OPTIONS "-fno-ipa-cp;-fno-ipa-sra;-fno-partial-inlining"'
    if old.count(token)!=1:raise RuntimeError("unexpected upstream IPA registration")
    flags=selected["flags"]
    base=("-fno-ipa-cp","-fno-ipa-sra","-fno-partial-inlining")
    if tuple(flags) not in [tuple(f for f in v if f not in base) for _,v in VARIANTS]:raise RuntimeError("unexpected variant")
    if flags:cm.write_text(old+'\\nset_property(SOURCE external/neptun_ui_lab/main.cpp APPEND PROPERTY COMPILE_OPTIONS "'+';'.join(flags)+'")\\n')
'''+s[end:]
    p.write_text(s)
    for p in WORK.rglob('*.py'):compile(p.read_text(),str(p),'exec')
    (EV/'N261211_reference_binding.json').write_text(json.dumps({'status':'REFERENCE_PASS','artifact':16544292155,'archive_sha256':'5d8f69e3c719a680351a9211cb65683c0aa875622e63c8f32a79b88600e9e49c','target':t,'helpers':{str(p.relative_to(WORK)):digest(p) for p in WORK.rglob('*.py')}},indent=2)+'\n')
    print('N261211 SHARED REFERENCE / 393-FIELD EXACT ABI DELTA PASS')
def prepare_trace():
    # n_261211 added exactly one comment, not a new access to SharedMemory.
    header=UP/'firmware/common/message.hpp'
    req(git(UP,'hash-object','firmware/common/message.hpp')=='8b5e605097b5745c96087b07b8725eecbf6e44e7','message.hpp pin')
    origin=SDK/'p06e4c2_f6_f2/prepare_trace.py'
    dest=WORK/'prepare_trace_n261211.py'
    req(not dest.exists(),'trace migration already staged')
    source=origin.read_text()
    old="sdk=Path(__file__).resolve().parent"
    req(source.count(old)==1,'trace source path anchor')
    source=source.replace(old,"sdk=Path('neptun_hackrf_sdk/p06e4c2_f6_f2').resolve()")
    anchor="assert headers=={'firmware/common/portapack_shared_memory.hpp'},headers"
    req(source.count(anchor)==1,'trace header guard anchor')
    replacement="""# Preserve the full raw grep inventory; exclude only the one pinned comment.
comment="    // receiver noise for the app's encryption, kept up by the image at the start of bb_data"
def audit_headers(lines):
    hits=[line for line in lines if line.startswith('firmware/common/message.hpp:') and 'bb_data' in line]
    assert len(hits)==1 and hits[0].split(':',2)[2]==comment,hits
    remaining=[line for line in lines if line not in hits]
    headers={line.split(':',1)[0] for line in remaining if 'bb_data' in line and line.split(':',1)[0].startswith(('firmware/baseband/','firmware/common/')) and Path(line.split(':',1)[0]).suffix in ('.h','.hpp','.hh','.hxx')}
    assert headers=={'firmware/common/portapack_shared_memory.hpp'},headers
lines=result.stdout.splitlines()
audit_headers(lines)
# Negative controls: an additional real access in message.hpp or any other
# header must still fail. Original inventory and source pin remain mandatory.
for bad in ('firmware/common/message.hpp:999: auto x = bb_data;', 'firmware/common/unexpected.hpp:1: auto x = bb_data;'):
    try:audit_headers(lines+[bad])
    except AssertionError:pass
    else:raise AssertionError('trace scope negative accepted: '+bad)
print('N261211 TRACE COMMENT CLASSIFICATION PASS; 2 negatives rejected')
"""
    source=source.replace(anchor,replacement)
    compile(source,str(dest),'exec')
    dest.write_text(source)
    subprocess.run([sys.executable,str(dest)],check=True)
def ipa_source():
    p=UP/'firmware/application/external/external.cmake'
    s=p.read_text()
    token='set_source_files_properties(\n\t${EXTCPPSRC}\n\tPROPERTIES COMPILE_OPTIONS "-fno-ipa-cp;-fno-ipa-sra;-fno-partial-inlining"'
    req(s.count(token)==1,'unexpected native IPA source scope')
    print('N261211 native IPA source registration PASS')
def ipa_verify():
    def read(p):
        d={}
        for row in json.loads(p.read_text()):
            args=row.get('arguments') or shlex.split(row['command'])
            f=row['file']
            if '/firmware/application/' not in f:continue
            k=f.split('/firmware/application/',1)[1]
            d.setdefault(k,[]).append(tuple(args.count(flag) for flag in FLAGS))
            if k=='external/neptun_ui_lab/main.cpp':req(not any(flag in args for flag in ('-fipa-cp','-fipa-sra','-fpartial-inlining','-flto')),'conflicting target IPA flag')
        return {k:sorted(v) for k,v in d.items()}
    a=read(REF/'mayhem/build/compile_commands.json')
    b=read(UP/'build/compile_commands.json')
    req(b.pop('external/neptun_ui_lab/main.cpp',None)==[(1,1,1)],'candidate IPA flags')
    req(a==b,'stock IPA scope changed')
    (EV/'F3_compile_scope.json').write_text(json.dumps({'pass':True,'stock_source_count':len(a),'candidate_flags':FLAGS},indent=2)+'\n')
    print('IPA scope PASS: exact stock flags retained')
if __name__=='__main__':
    req(not sys.flags.optimize,'Python optimization disabled')
    {'prepare':prepare,'prepare-trace':prepare_trace,'ipa-source':ipa_source,'ipa-verify':ipa_verify}[sys.argv[1]]()
