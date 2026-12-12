#!/usr/bin/env python3
"""HUNTER-only SDK migration. Qualified legacy helpers are copied, not modified.
Never flash, download a compiler, patch a PPMA header or relax a memory gate.
"""
from pathlib import Path
import datetime, hashlib, json, shlex, shutil, struct, subprocess, sys
ROOT=Path.cwd()
SDK=ROOT/'neptun_hackrf_sdk'
WORK=ROOT/'migration_sdk'
UP=ROOT/'mayhem'
LANE=SDK/'hunter_pro'
TARGET=LANE/'NEPTUN_HUNTER_PRO_F8'
REF=ROOT/'reference/mayhem/build/firmware'
EV=ROOT/'evidence'
PIN='5a2d755e436bfb364c1058334e7387ba322cc96a'
SUB='3088846ec851347982610c6255da45f237a17b83'
OLDPIN='834076356ef40c1cd5160a920ce6d912e83db427'
OLD_ELF='240e6a878373fa6b747864a62db08d1ea1e4ea0b89260faa9af25987ea4eeeab'
OLD_BIN='e681dfcd21ae4b9fc48f9c16fa47a08e8371b8a1042e0c9a4ad4513d13dc5c9f'
OLD_ABI='0e156abdae8afd3a89a64134aa8ac94851e4dcb69c63e4c31dd300b8e0e74db1'
OFFICIAL_NORMALIZED='d2f8296782e651a333da9358b533d1df3d453a01860250c2a66210b0e05bb1e8'
OFFICIAL_BIN='02a9f38cedcea11d699525880f445c6f709d554cc16f9a8116573bf95e9f7abc'
N=393
FLAGS=('-fno-ipa-cp','-fno-ipa-sra','-fno-partial-inlining')
APPS=('calculator','font_viewer','mcu_temperature','stopwatch','spec_an')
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
def normalized(b):
    req(len(b)==4194304 and sum(x[0] for x in struct.iter_unpack('<I',b))&0xffffffff==0,'firmware size/checksum')
    n=bytearray(b)
    for o,z,f in ((0xbbb0f,11,'%b %d %Y'),(0xbbb36,8,'%H:%M:%S')):
        req(b[o+z]==0,'build stamp terminator')
        datetime.datetime.strptime(b[o:o+z].decode('ascii'),f)
        n[o:o+z]=bytes(z)
    n[-4:]=bytes(4)
    return bytes(n)
def bootstrap():
    req(git(UP,'rev-parse','HEAD')==PIN and git(UP/'hackrf','rev-parse','HEAD')==SUB,'SDK pin')
    req(not git(UP,'status','--porcelain'),'stock checkout dirty')
    req(not WORK.exists(),'migration workspace already present')
    WORK.mkdir()
    for d in ('p04','p05','p06e4a','p06e4b','p06e4c1','p06e4c2_f1','p06a_f3'):
        shutil.copytree(SDK/d,WORK/d)
    (WORK/'hunter_pro').mkdir()
    for n in ('validate_f8.py','candidate_abi.py'):
        shutil.copy2(LANE/n,WORK/'hunter_pro'/n)
    patch(WORK/'p06e4b/abi_probe.py','"id.MAX":125','"id.MAX":133')
    patch(WORK/'p06e4c1/validate_combined.py','387','393',3)
    patch(WORK/'p06e4a/validate_m4_baseline.py','version==0x1021a7a0','version==0xf30eccf7')
    patch(WORK/'p04/validate_m0.py','0x1021a7a0','0xf30eccf7')
    for p in (WORK/'p04/validate_m0.py',WORK/'p05/firmware_qa.py'):
        patch(p,'0xbdb83','0xbbb0f')
        patch(p,'0xbdbaa','0xbbb36')
    patch(WORK/'hunter_pro/validate_f8.py','387','393',3)
    print('n_261211 migration helpers staged; stock reference still required')
def copy_reference():
    req(git(UP,'rev-parse','HEAD')==PIN and git(UP/'hackrf','rev-parse','HEAD')==SUB,'SDK pin')
    req(not git(UP,'status','--porcelain'),'stock checkout dirty')
    src=UP/'build/firmware'
    REF.mkdir(parents=True)
    files=['application/application.elf','application/application.map','portapack-mayhem-firmware.bin']+['application/'+x+'.ppma' for x in APPS]
    for name in files:
        p=REF/name;p.parent.mkdir(parents=True,exist_ok=True)
        shutil.copy2(src/name,p)
    shutil.copy2(UP/'build/compile_commands.json',REF.parent/'compile_commands.json')
    b=(REF/'portapack-mayhem-firmware.bin').read_bytes()
    n=sha(normalized(b))
    report={'sdk':'n_261211','commit':PIN,'hackrf':SUB,'board':'PRALINE','gcc':'9.2.1','version_md5':'0xf30eccf7',
            'official_run':48678907584,'official_artifact':16471324328,'official_bin_sha256':OFFICIAL_BIN,
            'expected_normalized_sha256':OFFICIAL_NORMALIZED,'actual_normalized_sha256':n,
            'stock_files':{x:digest(REF/x) for x in files}}
    (EV/'stock_reference.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))
    req(n==OFFICIAL_NORMALIZED,'stock firmware differs from official outside exact two timestamp fields and final checksum')
    for name in APPS:
        data=(REF/'application'/f'{name}.ppma').read_bytes()
        req(len(data)%4==0 and len(data)<=65536 and struct.unpack_from('<II',data,8)==(3,0xf30eccf7) and sum(x[0] for x in struct.iter_unpack('<I',data))&0xffffffff==0,'stock PPMA '+name)
    print('OFFICIAL STOCK MATCH PASS')
def unique(root,name):
    p=list(root.rglob(name));req(len(p)==1,'missing/ambiguous '+name);return p[0]
def bind_reference():
    # Revalidate archived original probe using unchanged baseline validator.
    sys.path.insert(0,str(SDK/'p06e4c1'))
    import validate_combined as old
    prev=old.abi_evidence(ROOT/'abi_reference_old')
    req(prev['manifest_sha256']==OLD_ABI,'legacy ABI digest')
    # Validate new probe tables, object bytes, report and exactly enumerated delta.
    fresh=ROOT/'abi_reference'
    rep=json.loads((fresh/'E4B_report.json').read_text())
    req(rep['status']=='E4B_ABI_BASELINE_PASS' and rep['fields_compared']==N and rep['negative_fixtures']==12 and rep['shared_size']==6728 and rep['shared_alignment']==8,'new ABI report')
    rows=[]
    for core in ('m0','m4'):
        a=json.loads(unique(ROOT/'abi_reference_old',f'abi_{core}.json').read_text())
        b=json.loads((fresh/f'abi_{core}.json').read_text())
        raw=(fresh/f'abi_{core}.bin').read_bytes()
        obj=old.arm.ELF(fresh/f'abi_{core}.o')
        req(len(a)==387 and len(b)==N and len(raw)==N*4 and tuple(b.values())==struct.unpack('<'+'I'*N,raw) and obj.sec('.neptun_abi')[1]==raw,'new ABI table')
        expected=dict(a);expected['id.MAX']=133;expected.update(NEW_IDS)
        req(b==expected,'unexpected ABI delta '+core)
        rows.append(b)
    req(rows[0]==rows[1],'stock M0/M4 ABI differs')
    abihash=sha(json.dumps(rows[0],sort_keys=True,separators=(',',':')).encode())
    report=json.loads((EV/'stock_reference.json').read_text())
    req(report['actual_normalized_sha256']==OFFICIAL_NORMALIZED and sha(normalized((REF/'portapack-mayhem-firmware.bin').read_bytes()))==OFFICIAL_NORMALIZED,'stock provenance')
    elf=digest(REF/'application/application.elf');binhash=digest(REF/'portapack-mayhem-firmware.bin')
    req(elf==report['stock_files']['application/application.elf'] and binhash==report['stock_files']['portapack-mayhem-firmware.bin'],'stock file changed')
    patch(WORK/'p04/validate_m0.py',OLD_ELF,elf)
    patch(WORK/'p06e4c2_f1/prebuild_import_audit.py',OLD_ELF,elf)
    patch(WORK/'p05/prepare.py',OLD_ELF,elf)
    patch(WORK/'p05/prepare.py',OLD_BIN,binhash)
    patch(WORK/'p05/prepare.py',OLDPIN,PIN)
    p=TARGET/'prepare_target.py'
    patch(p,OLDPIN,PIN)
    patch(p,OLD_ELF,elf)
    patch(p,OLD_BIN,binhash)
    patch(p,"SDK=ROOT/'neptun_hackrf_sdk'","SDK=ROOT/'migration_sdk'")
    patch(p,"subprocess.run([sys.executable,str(SDK/'p06a_f3/ipa_scope.py'),'prepare'],check=True)","# n_261211 applies qualified IPA options to EXTCPPSRC upstream.")
    patch(WORK/'hunter_pro/validate_f8.py',OLD_ABI,abihash)
    report['abi_entries']=N;report['abi_manifest_sha256']=abihash
    report['legacy_abi_delta']=dict(NEW_IDS,**{'id.MAX':133})
    (ROOT/'reference/TARGET.json').write_text(json.dumps(report,indent=2)+'\n')
    if not (ROOT/'reference/abi_reference').exists():shutil.copytree(fresh,ROOT/'reference/abi_reference')
    print('OFFICIAL REFERENCE AND 393-FIELD ABI PASS')
def reuse_reference():
    req(git(UP,'rev-parse','HEAD')==PIN and git(UP/'hackrf','rev-parse','HEAD')==SUB,'SDK pin')
    req(not git(UP,'status','--porcelain'),'stock checkout dirty')
    report=json.loads((ROOT/'reference/TARGET.json').read_text())
    expected={
        'application/application.elf':'504df8b8fe0fa18d6144abc65b177ca1af34e1b7797359b942e40bff3d2a3f98',
        'application/application.map':'a2de1a262dd5ced3fde88bd17bbeba9fca4ac0d7445d9b1b21e6814b7788724d',
        'portapack-mayhem-firmware.bin':'48a5990a3572fb4c8fcb46e065102bcce2370d0139ce8f599aa529d98a41a9e6',
        'application/calculator.ppma':'ff9903c71e65feccb48e6c9168e50c55e6f00eaa422a528a48ea9e3bae30e106',
        'application/font_viewer.ppma':'475ba1008fdf4b26161c1b2e24ee45e1ae876ffe46c9a07ed69d87cb98151b95',
        'application/mcu_temperature.ppma':'c282c0057834112343735eeb28a4b49634695683baff17a3b40bfb97b62ed767',
        'application/stopwatch.ppma':'c907f40fe640427cc193f2d9da3fcb3d4813c3dfdd420fe7caedbd70b33501b6',
        'application/spec_an.ppma':'b42c2c4850f7aa2b8225b7e17ac1d280afeee1fa7fe25b3713999c38f2872e14'}
    req(report['commit']==PIN and report['hackrf']==SUB and report['board']=='PRALINE' and report['gcc']=='9.2.1' and report['stock_files']==expected,'wrong reference identity')
    req(all(digest(REF/x)==v for x,v in expected.items()),'reference file hash')
    req(sha(normalized((REF/'portapack-mayhem-firmware.bin').read_bytes()))==OFFICIAL_NORMALIZED,'official normalized reference')
    req(report['abi_entries']==N and report['abi_manifest_sha256']=='4cffc629dd3e4c3a8d621efd9c84f26eed9cc5a0a1a32e350076e8258c0ba9ff','reference ABI identity')
    (EV/'stock_reference.json').write_text(json.dumps(report,indent=2)+'\n')
    shutil.copytree(ROOT/'reference/abi_reference',ROOT/'abi_reference')
    bind_reference()
    print('CI32 exact reference reused: all stock files and ABI verified')
def verify_ipa():
    def read(p):
        d={}
        for row in json.loads(p.read_text()):
            args=row.get('arguments') or shlex.split(row['command'])
            f=row['file']
            if '/firmware/application/' not in f:continue
            k=f.split('/firmware/application/',1)[1]
            # A stock source may occur in more than one target: preserve multiplicity.
            if k not in d:d[k]=[]
            d[k].append(tuple(args.count(flag) for flag in FLAGS))
            if any(flag in args for flag in ('-fipa-cp','-fipa-sra','-fpartial-inlining')) and k=='external/neptun_ui_lab/main.cpp':
                raise ValueError('conflicting candidate IPA flag')
        return {k:sorted(v) for k,v in d.items()}
    a=read(REF.parent/'compile_commands.json')
    b=read(UP/'build/compile_commands.json')
    req(b.pop('external/neptun_ui_lab/main.cpp',None)==[(1,1,1)],'candidate IPA flags')
    req(a==b,'stock IPA scope changed')
    (EV/'F91_IPA_SCOPE.json').write_text(json.dumps({'status':'PASS','stock_source_count':len(a),'candidate_flags':FLAGS},indent=2)+'\n')
    print('IPA scope PASS: exact stock flag inventory retained')
def final_check():
    b=(UP/'build/firmware/application/neptun_ui_lab.ppma').read_bytes()
    req(struct.unpack_from('<II',b,8)==(3,0xf30eccf7),'PPMA target header')
    req(len(b)<=65536 and len(b)%4==0 and sum(x[0] for x in struct.iter_unpack('<I',b))&0xffffffff==0,'PPMA bounds/checksum')
    meta=json.loads((ROOT/'reference/TARGET.json').read_text())
    meta['hunter_ppma_sha256']=sha(b);meta['hunter_ppma_bytes']=len(b)
    meta['hunter_commit']=git(ROOT,'rev-parse','HEAD')
    (EV/'F91_TARGET.json').write_text(json.dumps(meta,indent=2)+'\n')
    print('PPMA target header and checksum PASS')
if __name__=='__main__':
    req(not sys.flags.optimize,'Python optimization disabled')
    {'bootstrap':bootstrap,'reuse-reference':reuse_reference,'copy-reference':copy_reference,'bind-reference':bind_reference,'verify-ipa':verify_ipa,'final-check':final_check}[sys.argv[1]]()
