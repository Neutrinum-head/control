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
def prepare_f2():
    # No HUNTER recompilation or source switch in a populated build tree.
    prior=ROOT/'prior_ci37'
    expected={
        'n-HUNTER.ppma':'85dea24da2494901f011dbfc0ad6c1623d803e37d953e9e0e3ca8ac22a7000c8',
        'n-HLOG.ppma':'3ba3f2fbf8ab1cbe84b7cde43d2ed1e33915d31cc8da04a52a8c854ffa6ea6a7',
        'TARGET.json':'61155dbc89d056357617bf3a560a7b658114e9ebd3ad29bf2856f044907ed1b5',
        'HLOG_TARGET.json':'d3e2cc69fd602df9300e226cc4071160c922cacc7150b66736f9d2dbd8a0970a',
        'SHA256SUMS.txt':'120b244c94883cfec5ecc946bbeadc69d3b22149e52d4618eb2d04cb5d5bc012'}
    req(all((prior/k).is_file() and sha(prior/k)==v for k,v in expected.items()),'CI37 artifact hash mismatch')
    req(json.loads((prior/'HLOG_TARGET.json').read_text())['status']=='HLOG_M0_STATIC_PASS','CI37 HLOG rollback status')
    req(json.loads((prior/'TARGET.json').read_text())['hunter_commit']=='4932b5511a0b0c87876d4d59b194f4a3ac022858','CI37 HUNTER provenance')
    req(not (UP/'build').exists() and not APP.exists(),'F2 requires fresh build tree')
    req(subprocess.check_output(['git','-C',str(UP),'rev-parse','HEAD'],text=True).strip()=='5a2d755e436bfb364c1058334e7387ba322cc96a','SDK pin')
    req(not subprocess.check_output(['git','-C',str(UP),'status','--porcelain'],text=True).strip(),'SDK not clean')
    # Existing p05 helper registers only a tier-0 M0 app, without touching baseband.
    f2=LANE/'hlog_f2'
    subprocess.run([sys.executable,str(ROOT/'migration_sdk/p05/prepare.py'),str(f2/'main.cpp')],check=True)
    common=('hunter_pro_measurement.hpp','p02_protocol.hpp','p02_sdk_bridge.hpp','rx_capture_guard.hpp','range_plan.hpp','hunter_pro_p03_m0.hpp','history.hpp','session.hpp','storage.hpp','log_batch.hpp','archive_owner.hpp','archive_stream.hpp','archive_reducer.hpp','notification_sequence.hpp')
    for name in common:
        shutil.copyfile(TARGET/name,APP/name)
        req(sha(TARGET/name)==sha(APP/name),'M0 dependency copy '+name)
    for name in ('main.cpp','hlog_fat_source.hpp','hlog_cursor.hpp','hlog_browser.hpp'):
        shutil.copyfile(f2/name,APP/name)
        req(sha(f2/name)==sha(APP/name),'F2 source copy '+name)
    shutil.copyfile(SRC/'hlog_reader.hpp',APP/'hlog_reader.hpp')
    req(sha(SRC/'hlog_reader.hpp')==sha(APP/'hlog_reader.hpp'),'reader copy')
    req(not subprocess.check_output(['git','-C',str(UP),'diff','--name-only','--','firmware/baseband'],text=True).strip(),'baseband change forbidden')
    (ROOT/'candidate').mkdir()
    for name in ('n-HUNTER.ppma','TARGET.json'):shutil.copyfile(prior/name,ROOT/'candidate'/name)
    EV.mkdir(parents=True,exist_ok=True)
    (EV/'reused_ci37.json').write_text(json.dumps({'run':49275648477,'artifact':16748165008,'hashes':expected,'scope':'HUNTER unchanged; HLOG F1 retained as rollback; HLOG F2 new M0 build'},indent=2)+'\n')
    print('HLOG F2 source prepared in clean SDK; CI37 HUNTER reused; no M4 registration')
def prepare_f3():
    # No HUNTER recompilation or source switch in a populated build tree.
    prior=ROOT/'prior_ci39'
    expected={"n-HUNTER.ppma":"85dea24da2494901f011dbfc0ad6c1623d803e37d953e9e0e3ca8ac22a7000c8","n-HLOG.ppma":"c7fdf0cc86a1e00acbe5bc9ec2483f9268727052ee92c86c5101b04507d8b969","TARGET.json":"61155dbc89d056357617bf3a560a7b658114e9ebd3ad29bf2856f044907ed1b5","HLOG_TARGET.json":"4d5ed9418f4652e6704684bc1c72be2d116b488346e82024c44eea39fe79a9c8","SHA256SUMS.txt":"6c63c2fcd004782ba4be494478523183bc7100b5782f7f1e6f7f3cc07b6dbe99"}
    req(all((prior/k).is_file() and sha(prior/k)==v for k,v in expected.items()),'CI39 artifact hash mismatch')
    req(json.loads((prior/'HLOG_TARGET.json').read_text())['status']=='HLOG_M0_STATIC_PASS' and json.loads((prior/'HLOG_TARGET.json').read_text())['hlog_version']=='F2','CI39 HLOG rollback status')
    req(json.loads((prior/'TARGET.json').read_text())['hunter_commit']=='4932b5511a0b0c87876d4d59b194f4a3ac022858','CI39 HUNTER provenance')
    req(not (UP/'build').exists() and not APP.exists(),'F3 requires fresh build tree')
    req(subprocess.check_output(['git','-C',str(UP),'rev-parse','HEAD'],text=True).strip()=='5a2d755e436bfb364c1058334e7387ba322cc96a','SDK pin')
    req(not subprocess.check_output(['git','-C',str(UP),'status','--porcelain'],text=True).strip(),'SDK not clean')
    # Existing p05 helper registers only a tier-0 M0 app, without touching baseband.
    f3=LANE/'hlog_f3'
    subprocess.run([sys.executable,str(ROOT/'migration_sdk/p05/prepare.py'),str(f3/'main.cpp')],check=True)
    common=('hunter_pro_measurement.hpp','p02_protocol.hpp','p02_sdk_bridge.hpp','rx_capture_guard.hpp','range_plan.hpp','hunter_pro_p03_m0.hpp','history.hpp','session.hpp','storage.hpp','log_batch.hpp','archive_owner.hpp','archive_stream.hpp','archive_reducer.hpp','notification_sequence.hpp')
    for name in common:
        shutil.copyfile(TARGET/name,APP/name)
        req(sha(TARGET/name)==sha(APP/name),'M0 dependency copy '+name)
    for name in ('main.cpp','hlog_fat_source.hpp','hlog_cursor.hpp','hlog_browser.hpp','neptun_ui_common.hpp','hlog_catalog.hpp','hlog_navigation.hpp','hlog_catalog_adapter.hpp'):
        shutil.copyfile(f3/name,APP/name)
        req(sha(f3/name)==sha(APP/name),'F3 source copy '+name)
    shutil.copyfile(SRC/'hlog_reader.hpp',APP/'hlog_reader.hpp')
    req(sha(SRC/'hlog_reader.hpp')==sha(APP/'hlog_reader.hpp'),'reader copy')
    req(not subprocess.check_output(['git','-C',str(UP),'diff','--name-only','--','firmware/baseband'],text=True).strip(),'baseband change forbidden')
    (ROOT/'candidate').mkdir()
    for name in ('n-HUNTER.ppma','TARGET.json'):shutil.copyfile(prior/name,ROOT/'candidate'/name)
    EV.mkdir(parents=True,exist_ok=True)
    (EV/'reused_ci39.json').write_text(json.dumps({'run':49329192688,'artifact':16778280001,'hashes':expected,'scope':'HUNTER unchanged; HLOG F2 retained as rollback; HLOG F3 new M0 build'},indent=2)+'\n')
    print('HLOG F3 source prepared in clean SDK; CI39 HUNTER reused; no M4 registration')
def prepare_f4():
    # No HUNTER recompilation or source switch in a populated build tree.
    prior=ROOT/'prior_ci41'
    expected={"n-HUNTER.ppma":"85dea24da2494901f011dbfc0ad6c1623d803e37d953e9e0e3ca8ac22a7000c8","n-HLOG.ppma":"fefe856ebb40afb6363d4dc99a7b43820b3e67d29382d49e16d23240cbce611a","TARGET.json":"61155dbc89d056357617bf3a560a7b658114e9ebd3ad29bf2856f044907ed1b5","HLOG_TARGET.json":"62ddee58fa34e3da7031c1700ca268a32dae043cc0b81373cf86c43924bac53d","SHA256SUMS.txt":"8fb363373e3bf3760bd065bf0a78de2eaf8f34ec2cb2a78f7c6096447e582f3d"}
    req(all((prior/k).is_file() and sha(prior/k)==v for k,v in expected.items()),'CI41 artifact hash mismatch')
    req(json.loads((prior/'HLOG_TARGET.json').read_text())['status']=='HLOG_M0_STATIC_PASS' and json.loads((prior/'HLOG_TARGET.json').read_text())['hlog_version']=='F3','CI41 HLOG rollback status')
    req(json.loads((prior/'TARGET.json').read_text())['hunter_commit']=='4932b5511a0b0c87876d4d59b194f4a3ac022858','CI41 HUNTER provenance')
    req(not (UP/'build').exists() and not APP.exists(),'F4 requires fresh build tree')
    req(subprocess.check_output(['git','-C',str(UP),'rev-parse','HEAD'],text=True).strip()=='5a2d755e436bfb364c1058334e7387ba322cc96a','SDK pin')
    req(not subprocess.check_output(['git','-C',str(UP),'status','--porcelain'],text=True).strip(),'SDK not clean')
    # Existing p05 helper registers only a tier-0 M0 app, without touching baseband.
    f4=LANE/'hlog_f4'
    subprocess.run([sys.executable,str(ROOT/'migration_sdk/p05/prepare.py'),str(f4/'main.cpp')],check=True)
    common=('hunter_pro_measurement.hpp','p02_protocol.hpp','p02_sdk_bridge.hpp','rx_capture_guard.hpp','range_plan.hpp','hunter_pro_p03_m0.hpp','history.hpp','session.hpp','storage.hpp','log_batch.hpp','archive_owner.hpp','archive_stream.hpp','archive_reducer.hpp','notification_sequence.hpp')
    for name in common:
        shutil.copyfile(TARGET/name,APP/name)
        req(sha(TARGET/name)==sha(APP/name),'M0 dependency copy '+name)
    for name in ('main.cpp','hlog_fat_source.hpp','hlog_cursor.hpp','hlog_browser.hpp','neptun_ui_common.hpp','hlog_catalog.hpp','hlog_navigation.hpp','hlog_catalog_adapter.hpp','hlog_search.hpp','hlog_search_core.hpp'):
        shutil.copyfile(f4/name,APP/name)
        req(sha(f4/name)==sha(APP/name),'F4 source copy '+name)
    shutil.copyfile(SRC/'hlog_reader.hpp',APP/'hlog_reader.hpp')
    req(sha(SRC/'hlog_reader.hpp')==sha(APP/'hlog_reader.hpp'),'reader copy')
    req(not subprocess.check_output(['git','-C',str(UP),'diff','--name-only','--','firmware/baseband'],text=True).strip(),'baseband change forbidden')
    (ROOT/'candidate').mkdir()
    for name in ('n-HUNTER.ppma','TARGET.json'):shutil.copyfile(prior/name,ROOT/'candidate'/name)
    EV.mkdir(parents=True,exist_ok=True)
    (EV/'reused_ci41.json').write_text(json.dumps({'run':49659330642,'artifact':16936863072,'hashes':expected,'scope':'HUNTER unchanged; HLOG F3 retained as rollback; HLOG F4 new M0 build'},indent=2)+'\n')
    print('HLOG F4 source prepared in clean SDK; CI41 HUNTER reused; no M4 registration')
def prepare_f41():
    # No HUNTER recompilation or source switch in a populated build tree.
    prior=ROOT/'prior_ci44'
    expected={"n-HUNTER.ppma":"85dea24da2494901f011dbfc0ad6c1623d803e37d953e9e0e3ca8ac22a7000c8","n-HLOG.ppma":"e4f756ac186affd5d078991276f8155e1cb69ff80eed427855fd1ed051e36de5","TARGET.json":"61155dbc89d056357617bf3a560a7b658114e9ebd3ad29bf2856f044907ed1b5","HLOG_TARGET.json":"bdd442390b349d43848e8dac81095fcc63471371784cb147c91c9aec878947b2","SHA256SUMS.txt":"7461725b0bfc148d47e1c663e16ade50d2ee4c632166b4a61ce2c5aa2caeecc7"}
    req(all((prior/k).is_file() and sha(prior/k)==v for k,v in expected.items()),'CI44 artifact hash mismatch')
    req(json.loads((prior/'HLOG_TARGET.json').read_text())['status']=='HLOG_M0_STATIC_PASS' and json.loads((prior/'HLOG_TARGET.json').read_text())['hlog_version']=='F4','CI44 HLOG rollback status')
    req(json.loads((prior/'TARGET.json').read_text())['hunter_commit']=='4932b5511a0b0c87876d4d59b194f4a3ac022858','CI44 HUNTER provenance')
    req(not (UP/'build').exists() and not APP.exists(),'F4.1 requires fresh build tree')
    req(subprocess.check_output(['git','-C',str(UP),'rev-parse','HEAD'],text=True).strip()=='5a2d755e436bfb364c1058334e7387ba322cc96a','SDK pin')
    req(not subprocess.check_output(['git','-C',str(UP),'status','--porcelain'],text=True).strip(),'SDK not clean')
    # Existing p05 helper registers only a tier-0 M0 app, without touching baseband.
    f41=LANE/'hlog_f41'
    subprocess.run([sys.executable,str(ROOT/'migration_sdk/p05/prepare.py'),str(f41/'main.cpp')],check=True)
    common=('hunter_pro_measurement.hpp','p02_protocol.hpp','p02_sdk_bridge.hpp','rx_capture_guard.hpp','range_plan.hpp','hunter_pro_p03_m0.hpp','history.hpp','session.hpp','storage.hpp','log_batch.hpp','archive_owner.hpp','archive_stream.hpp','archive_reducer.hpp','notification_sequence.hpp')
    for name in common:
        shutil.copyfile(TARGET/name,APP/name)
        req(sha(TARGET/name)==sha(APP/name),'M0 dependency copy '+name)
    for name in ('main.cpp','hlog_fat_source.hpp','hlog_cursor.hpp','hlog_browser.hpp','neptun_ui_common.hpp','hlog_catalog.hpp','hlog_navigation.hpp','hlog_catalog_adapter.hpp','hlog_search.hpp','hlog_search_core.hpp','hlog_analysis.hpp'):
        shutil.copyfile(f41/name,APP/name)
        req(sha(f41/name)==sha(APP/name),'F4.1 source copy '+name)
    shutil.copyfile(SRC/'hlog_reader.hpp',APP/'hlog_reader.hpp')
    req(sha(SRC/'hlog_reader.hpp')==sha(APP/'hlog_reader.hpp'),'reader copy')
    req(not subprocess.check_output(['git','-C',str(UP),'diff','--name-only','--','firmware/baseband'],text=True).strip(),'baseband change forbidden')
    (ROOT/'candidate').mkdir()
    for name in ('n-HUNTER.ppma','TARGET.json'):shutil.copyfile(prior/name,ROOT/'candidate'/name)
    EV.mkdir(parents=True,exist_ok=True)
    (EV/'reused_ci44.json').write_text(json.dumps({'run':49771843334,'artifact':16987195267,'hashes':expected,'scope':'HUNTER unchanged; HLOG F4 retained as rollback; HLOG F4.1 new M0 build'},indent=2)+'\n')
    print('HLOG F4.1 source prepared in clean SDK; CI44 HUNTER reused; no M4 registration')
def prepare_f42():
    # No HUNTER recompilation or source switch in a populated build tree.
    prior=ROOT/'prior_ci46'
    expected={"n-HUNTER.ppma":"85dea24da2494901f011dbfc0ad6c1623d803e37d953e9e0e3ca8ac22a7000c8","n-HLOG.ppma":"9e6b3b922790b0a6199acc4479a0c2d27472bd586121aef8458936bb5eb42980","TARGET.json":"61155dbc89d056357617bf3a560a7b658114e9ebd3ad29bf2856f044907ed1b5","HLOG_TARGET.json":"b9786ea27ac97bb871d831aa6fdf45b8762896407886a52c568d74481db4cee9","SHA256SUMS.txt":"67b996467fb8bb07794f03cffb03214defbd7ee8285c560ad6a647f79e15a026"}
    req(all((prior/k).is_file() and sha(prior/k)==v for k,v in expected.items()),'CI46 artifact hash mismatch')
    req(json.loads((prior/'HLOG_TARGET.json').read_text())['status']=='HLOG_M0_STATIC_PASS' and json.loads((prior/'HLOG_TARGET.json').read_text())['hlog_version']=='F4.1','CI46 HLOG rollback status')
    req(json.loads((prior/'TARGET.json').read_text())['hunter_commit']=='4932b5511a0b0c87876d4d59b194f4a3ac022858','CI46 HUNTER provenance')
    req(not (UP/'build').exists() and not APP.exists(),'F4.2 requires fresh build tree')
    req(subprocess.check_output(['git','-C',str(UP),'rev-parse','HEAD'],text=True).strip()=='5a2d755e436bfb364c1058334e7387ba322cc96a','SDK pin')
    req(not subprocess.check_output(['git','-C',str(UP),'status','--porcelain'],text=True).strip(),'SDK not clean')
    # Existing p05 helper registers only a tier-0 M0 app, without touching baseband.
    f42=LANE/'hlog_f42'
    subprocess.run([sys.executable,str(ROOT/'migration_sdk/p05/prepare.py'),str(f42/'main.cpp')],check=True)
    common=('hunter_pro_measurement.hpp','p02_protocol.hpp','p02_sdk_bridge.hpp','rx_capture_guard.hpp','range_plan.hpp','hunter_pro_p03_m0.hpp','history.hpp','session.hpp','storage.hpp','log_batch.hpp','archive_owner.hpp','archive_stream.hpp','archive_reducer.hpp','notification_sequence.hpp')
    for name in common:
        shutil.copyfile(TARGET/name,APP/name)
        req(sha(TARGET/name)==sha(APP/name),'M0 dependency copy '+name)
    for name in ('main.cpp','hlog_fat_source.hpp','hlog_cursor.hpp','hlog_browser.hpp','neptun_ui_common.hpp','hlog_catalog.hpp','hlog_navigation.hpp','hlog_catalog_adapter.hpp','hlog_search.hpp','hlog_search_core.hpp','hlog_analysis.hpp'):
        shutil.copyfile(f42/name,APP/name)
        req(sha(f42/name)==sha(APP/name),'F4.2 source copy '+name)
    shutil.copyfile(SRC/'hlog_reader.hpp',APP/'hlog_reader.hpp')
    req(sha(SRC/'hlog_reader.hpp')==sha(APP/'hlog_reader.hpp'),'reader copy')
    req(not subprocess.check_output(['git','-C',str(UP),'diff','--name-only','--','firmware/baseband'],text=True).strip(),'baseband change forbidden')
    (ROOT/'candidate').mkdir()
    for name in ('n-HUNTER.ppma','TARGET.json'):shutil.copyfile(prior/name,ROOT/'candidate'/name)
    EV.mkdir(parents=True,exist_ok=True)
    (EV/'reused_ci46.json').write_text(json.dumps({'run':49825864985,'artifact':17015345928,'hashes':expected,'scope':'HUNTER unchanged; HLOG F4.1 retained as rollback; HLOG F4.2 new M0 build'},indent=2)+'\n')
    print('HLOG F4.2 source prepared in clean SDK; CI46 HUNTER reused; no M4 registration')
def prepare_f43():
    # No HUNTER recompilation or source switch in a populated build tree.
    prior=ROOT/'prior_ci48'
    expected={"n-HUNTER.ppma":"85dea24da2494901f011dbfc0ad6c1623d803e37d953e9e0e3ca8ac22a7000c8","n-HLOG.ppma":"dc7f31ae6de0bffd89bf2c52de4cb8446a6cfddbcd418a8f51c9b065c1065a19","TARGET.json":"61155dbc89d056357617bf3a560a7b658114e9ebd3ad29bf2856f044907ed1b5","HLOG_TARGET.json":"43939948af2f9818b4c5706ac8bb10b388f610e0dd5971918109ed2b7ea3a2dc","SHA256SUMS.txt":"eea8b4fbe59b02f2e0730db39d7f2e81cdc73c8bed663d614da4d91b2fbbdb92"}
    req(all((prior/k).is_file() and sha(prior/k)==v for k,v in expected.items()),'CI48 artifact hash mismatch')
    req(json.loads((prior/'HLOG_TARGET.json').read_text())['status']=='HLOG_M0_STATIC_PASS' and json.loads((prior/'HLOG_TARGET.json').read_text())['hlog_version']=='F4.2','CI48 HLOG rollback status')
    req(json.loads((prior/'TARGET.json').read_text())['hunter_commit']=='4932b5511a0b0c87876d4d59b194f4a3ac022858','CI48 HUNTER provenance')
    req(not (UP/'build').exists() and not APP.exists(),'F4.3 requires fresh build tree')
    req(subprocess.check_output(['git','-C',str(UP),'rev-parse','HEAD'],text=True).strip()=='5a2d755e436bfb364c1058334e7387ba322cc96a','SDK pin')
    req(not subprocess.check_output(['git','-C',str(UP),'status','--porcelain'],text=True).strip(),'SDK not clean')
    # Existing p05 helper registers only a tier-0 M0 app, without touching baseband.
    f43=LANE/'hlog_f43'
    subprocess.run([sys.executable,str(ROOT/'migration_sdk/p05/prepare.py'),str(f43/'main.cpp')],check=True)
    common=('hunter_pro_measurement.hpp','p02_protocol.hpp','p02_sdk_bridge.hpp','rx_capture_guard.hpp','range_plan.hpp','hunter_pro_p03_m0.hpp','history.hpp','session.hpp','storage.hpp','log_batch.hpp','archive_owner.hpp','archive_stream.hpp','archive_reducer.hpp','notification_sequence.hpp')
    for name in common:
        shutil.copyfile(TARGET/name,APP/name)
        req(sha(TARGET/name)==sha(APP/name),'M0 dependency copy '+name)
    for name in ('main.cpp','hlog_fat_source.hpp','hlog_cursor.hpp','hlog_browser.hpp','neptun_ui_common.hpp','hlog_catalog.hpp','hlog_navigation.hpp','hlog_catalog_adapter.hpp','hlog_search.hpp','hlog_search_core.hpp','hlog_analysis.hpp','hlog_rank.hpp'):
        shutil.copyfile(f43/name,APP/name)
        req(sha(f43/name)==sha(APP/name),'F4.3 source copy '+name)
    shutil.copyfile(SRC/'hlog_reader.hpp',APP/'hlog_reader.hpp')
    req(sha(SRC/'hlog_reader.hpp')==sha(APP/'hlog_reader.hpp'),'reader copy')
    req(not subprocess.check_output(['git','-C',str(UP),'diff','--name-only','--','firmware/baseband'],text=True).strip(),'baseband change forbidden')
    (ROOT/'candidate').mkdir()
    for name in ('n-HUNTER.ppma','TARGET.json'):shutil.copyfile(prior/name,ROOT/'candidate'/name)
    EV.mkdir(parents=True,exist_ok=True)
    (EV/'reused_ci48.json').write_text(json.dumps({'run':49857115616,'artifact':17028436823,'hashes':expected,'scope':'HUNTER unchanged; HLOG F4.2 retained as rollback; HLOG F4.3 new M0 build'},indent=2)+'\n')
    print('HLOG F4.3 source prepared in clean SDK; CI48 HUNTER reused; no M4 registration')
def prepare_f43_srr():
    # No HUNTER recompilation or source switch in a populated build tree.
    prior=ROOT/'prior_ci48'
    expected={"n-HUNTER.ppma":"85dea24da2494901f011dbfc0ad6c1623d803e37d953e9e0e3ca8ac22a7000c8","n-HLOG.ppma":"dc7f31ae6de0bffd89bf2c52de4cb8446a6cfddbcd418a8f51c9b065c1065a19","TARGET.json":"61155dbc89d056357617bf3a560a7b658114e9ebd3ad29bf2856f044907ed1b5","HLOG_TARGET.json":"43939948af2f9818b4c5706ac8bb10b388f610e0dd5971918109ed2b7ea3a2dc","SHA256SUMS.txt":"eea8b4fbe59b02f2e0730db39d7f2e81cdc73c8bed663d614da4d91b2fbbdb92"}
    req(all((prior/k).is_file() and sha(prior/k)==v for k,v in expected.items()),'CI48 artifact hash mismatch')
    req(json.loads((prior/'HLOG_TARGET.json').read_text())['status']=='HLOG_M0_STATIC_PASS' and json.loads((prior/'HLOG_TARGET.json').read_text())['hlog_version']=='F4.2','CI48 HLOG rollback status')
    req(json.loads((prior/'TARGET.json').read_text())['hunter_commit']=='4932b5511a0b0c87876d4d59b194f4a3ac022858','CI48 HUNTER provenance')
    req(not (UP/'build').exists() and not APP.exists(),'F4.3 requires fresh build tree')
    req(subprocess.check_output(['git','-C',str(UP),'rev-parse','HEAD'],text=True).strip()=='5a2d755e436bfb364c1058334e7387ba322cc96a','SDK pin')
    req(not subprocess.check_output(['git','-C',str(UP),'status','--porcelain'],text=True).strip(),'SDK not clean')
    # Existing p05 helper registers only a tier-0 M0 app, without touching baseband.
    f43=LANE/'hlog_f43_srr'
    subprocess.run([sys.executable,str(ROOT/'migration_sdk/p05/prepare.py'),str(f43/'main.cpp')],check=True)
    common=('hunter_pro_measurement.hpp','p02_protocol.hpp','p02_sdk_bridge.hpp','rx_capture_guard.hpp','range_plan.hpp','hunter_pro_p03_m0.hpp','history.hpp','session.hpp','storage.hpp','log_batch.hpp','archive_owner.hpp','archive_stream.hpp','archive_reducer.hpp','notification_sequence.hpp')
    for name in common:
        shutil.copyfile(TARGET/name,APP/name)
        req(sha(TARGET/name)==sha(APP/name),'M0 dependency copy '+name)
    for name in ('main.cpp','hlog_fat_source.hpp','hlog_cursor.hpp','hlog_browser.hpp','neptun_ui_common.hpp','hlog_catalog.hpp','hlog_navigation.hpp','hlog_catalog_adapter.hpp','hlog_search.hpp','hlog_search_core.hpp','hlog_analysis.hpp','hlog_rank.hpp','hlog_time_key.hpp'):
        shutil.copyfile(f43/name,APP/name)
        req(sha(f43/name)==sha(APP/name),'F4.3 SRR source copy '+name)
    shutil.copyfile(SRC/'hlog_reader.hpp',APP/'hlog_reader.hpp')
    req(sha(SRC/'hlog_reader.hpp')==sha(APP/'hlog_reader.hpp'),'reader copy')
    req(not subprocess.check_output(['git','-C',str(UP),'diff','--name-only','--','firmware/baseband'],text=True).strip(),'baseband change forbidden')
    (ROOT/'candidate').mkdir()
    for name in ('n-HUNTER.ppma','TARGET.json'):shutil.copyfile(prior/name,ROOT/'candidate'/name)
    EV.mkdir(parents=True,exist_ok=True)
    (EV/'reused_ci48.json').write_text(json.dumps({'run':49857115616,'artifact':17028436823,'hashes':expected,'scope':'HUNTER unchanged; HLOG F4.2 retained as rollback; HLOG F4.3 new M0 build'},indent=2)+'\n')
    print('HLOG F4.3 SRR source prepared in clean SDK; CI48 HUNTER reused; no M4 registration')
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
    req({'f_open','f_read','f_lseek','f_close','f_opendir','f_readdir','f_closedir','f_stat','f_rename','f_unlink'}<=im,'missing scoped HLOG F2 transport')
    req(not (im & {'f_write','f_mkdir','f_truncate','f_sync','f_chmod','f_utime','f_expand','f_mkfs','f_fdisk'}),'HLOG content-write or directory mutation import forbidden')
    print('HLOG preflight imports PASS')
def final(version="F2"):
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
    report.update(status='HLOG_M0_STATIC_PASS',main=main,regression_apps=len(regress),heap_view_bytes=view,minimum_reserve=reserve,sdk='n_261211',hlog_version=version,scope='static only; no RF/M4; observation read-only, scoped confirmed rename/delete; actual heap/stack and UI hardware not tested')
    (ROOT/'candidate/HLOG_TARGET.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))
if __name__=='__main__':
    req(not sys.flags.optimize,'Python optimized')
    {'prepare':prepare,'prepare-f2':prepare_f2,'prepare-f3':prepare_f3,'prepare-f4':prepare_f4,'prepare-f41':prepare_f41,'prepare-f42':prepare_f42,'prepare-f43':prepare_f43,'prepare-f43-srr':prepare_f43_srr,'compile':compile_object,'preflight':preflight,'final':final,'final-f3':lambda:final('F3'),'final-f4':lambda:final('F4'),'final-f41':lambda:final('F4.1'),'final-f42':lambda:final('F4.2'),'final-f43':lambda:final('F4.3')}[sys.argv[1]]()
