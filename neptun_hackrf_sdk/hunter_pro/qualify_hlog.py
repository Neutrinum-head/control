#!/usr/bin/env python3
"""Independent M0-only HLOG qualification; preserve HUNTER candidate and stock gates."""
import pathlib,json,hashlib,sys,shutil,subprocess,shlex,struct,os
P=pathlib.Path; ROOT=P.cwd();SDK=ROOT/'neptun_hackrf_sdk';UP=ROOT/'mayhem';EV=ROOT/'evidence/hlog'
LANE=SDK/'hunter_pro';TARGET=LANE/'NEPTUN_HUNTER_PRO_F8'
SRC=TARGET/'audit_f92/hlog'
APP=UP/'firmware/application/external/neptun_ui_lab'
REF=ROOT/'reference/mayhem/build/firmware/application/application.elf'
def req(ok,msg):
    if not ok:raise ValueError(msg)
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def prepare():
    req((ROOT/'candidate/n-HUNTER.ppma').is_file(),'preserve HUNTER first')
    req((ROOT/'evidence/HP08_report.json').is_file() and json.loads((ROOT/'evidence/HP08_report.json').read_text())['status']=='HP08_COMBINED_STATIC_PASS','HUNTER static gate')
    req(subprocess.check_output(['git','-C',str(UP),'rev-parse','HEAD'],text=True).strip()=='5a2d755e436bfb364c1058334e7387ba322cc96a','SDK pin')
    subprocess.run(['git','-C',str(UP),'restore','--','firmware/baseband/CMakeLists.txt'],check=True)
    # CI35: copy2 preserved source timestamps and Make reused the HUNTER TU.
    row,args=command(UP)
    target=P(row['directory'])/args[args.index('-o')+1]
    obj=UP/target.relative_to('/havoc')
    expected=UP/'build/firmware/application/CMakeFiles/application.elf.dir/external/neptun_ui_lab/main.cpp.obj'
    req(obj.resolve()==expected.resolve() and obj.is_file() and not obj.is_symlink(),'expected prior HUNTER object')
    for name in ('main.cpp','hlog_reader.hpp','hlog_fat_source.hpp'):
        shutil.copyfile(SRC/name,APP/name)
        req(sha(SRC/name)==sha(APP/name),'HLOG source copy mismatch: '+name)
    # Docker uses root-owned generated directories (CI36 EACCES).
    # Only this exact, previously validated generated object may be removed.
    req(obj.resolve()==expected and obj.is_file() and not obj.is_symlink(),'unsafe object path')
    print('Generated object owner uid=',obj.stat().st_uid,'parent uid=',obj.parent.stat().st_uid)
    try:
        obj.unlink()
    except PermissionError:
        subprocess.run(['/usr/bin/sudo','-n','--','/usr/bin/rm','--',str(obj)],check=True)
    req(not obj.exists() and not obj.is_symlink(),'HUNTER object invalidation')
    print('HLOG target object invalidated; required fresh compile')
    EV.mkdir(parents=True,exist_ok=True)
    print('HLOG source prepared: no M4 target registration')
def command(root):
    rows=[r for r in json.loads((root/'build/compile_commands.json').read_text()) if r['file'].endswith('/firmware/application/external/neptun_ui_lab/main.cpp')]
    req(len(rows)==1,'HLOG compile command')
    row=rows[0];args=row.get('arguments') or shlex.split(row['command'])
    req('-mcpu=cortex-m0' in args and '-DPRALINE' in args and args.count('-o')==1 and args.count('-c')==1 and not any(x.startswith('-flto') or x in ('-MD','-MMD','-MF','-MT','-MQ') for x in args),'unexpected target flags')
    return row,args
def compile_object():
    root=P('/havoc');row,args=command(root)
    args[args.index('-o')+1]='/evidence/candidate.o'
    (P('/evidence')/'compile_command.json').write_text(json.dumps(row,indent=2)+'\n')
    subprocess.run(args,cwd=row['directory'],check=True)
def imports(p):
    sys.path.insert(0,str(ROOT/'migration_sdk/p06e4c2_f1'))
    import prebuild_import_audit as gate
    return gate.imports(p)
def preflight():
    sys.path.insert(0,str(ROOT/'migration_sdk/p04'))
    from compare_main_elf import load
    req(sha(REF)=='504df8b8fe0fa18d6144abc65b177ca1af34e1b7797359b942e40bff3d2a3f98','reference ELF')
    _,names=load('readelf',REF)
    im=imports(EV/'candidate.o');missing=sorted(im-set(names))
    forbidden=sorted(n for n in im if any(x in n for x in ('baseband9run_image','baseband8shutdown','transmitter_model','receiver_model','_ZN5radio')))
    report={'imports':sorted(im),'missing':missing,'forbidden':forbidden}
    (EV/'imports.json').write_text(json.dumps(report,indent=2)+'\n')
    req(not missing and not forbidden,'HLOG missing or RF imports: '+str(missing+forbidden))
    req({'f_open','f_read','f_lseek','f_close','f_opendir','f_readdir','f_closedir'}<=im,'missing native read-only transport')
    req(not (im & {'f_write','f_unlink','f_rename','f_mkdir','f_truncate','f_sync','f_chmod','f_utime','f_expand','f_mkfs','f_fdisk'}),'HLOG write import forbidden')
    print('HLOG preflight imports PASS')
def final():
    sys.path.insert(0,str(ROOT/'migration_sdk/p04'))
    import validate_m0 as m0
    from audit_veneer import ELF,compare
    row,args=command(UP);req(row==json.loads((EV/'compile_command.json').read_text()),'HLOG compile command changed')
    path=P(row['directory'])/args[args.index('-o')+1]
    actual=UP/path.relative_to('/havoc')
    req(imports(actual)==set(json.loads((EV/'imports.json').read_text())['imports']),'linked HLOG import delta')
    cand=UP/'build/firmware/application/application.elf';app='neptun_ui_lab';ppma=cand.with_name(app+'.ppma')
    req(sha(REF)==m0.REF_SHA,'reference ELF')
    a,b=ELF(REF),ELF(cand);main=m0.main_layout(a,b,REF,cand)
    regress=[compare(a,b,'.external_app_'+n) for n in m0.APPS]
    req(all(x['pass'] for x in regress),'HLOG stock external regression')
    report=m0.probe(a,b,app,ppma)
    raw=ppma.read_bytes();req(raw[16:32]==b'n-HLOG'.ljust(16,b'\0') and raw[76:84]==bytes(8),'HLOG launcher/M4 metadata')
    addr,section,idx=b.sec('.external_app_'+app)
    matches=[(val,size) for name,val,size,info,si in b.syms if si==idx and (name=='hlog_budget' or name.endswith('L11hlog_budgetE')) and size==8]
    req(len(matches)==1,'unique HLOG heap budget')
    off=matches[0][0]-addr;req(84<=off<=len(section)-8 and off%4==0,'heap budget range')
    view,reserve=struct.unpack_from('<II',section,off);req(0<view<=14336 and reserve==2048,'heap limit')
    for name in ('application.elf','application.map'):
        shutil.copy2(cand.with_name(name),EV/name)
    shutil.copy2(ppma,ROOT/'candidate/n-HLOG.ppma')
    report.update(status='HLOG_M0_STATIC_PASS',main=main,regression_apps=len(regress),heap_view_bytes=view,minimum_reserve=reserve,sdk='n_261211',scope='static only; no RF/M4; actual heap/stack and UI hardware not tested')
    (ROOT/'candidate/HLOG_TARGET.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))
if __name__=='__main__':
    req(not sys.flags.optimize,'Python optimized')
    {'prepare':prepare,'compile':compile_object,'preflight':preflight,'final':final}[sys.argv[1]]()
