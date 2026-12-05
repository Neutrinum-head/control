#!/usr/bin/env python3
"""Compile the native component with the pinned stock external app command."""
import hashlib,json,pathlib,shlex,subprocess
root=pathlib.Path('/havoc')
out=pathlib.Path('/evidence')
src=pathlib.Path('/sdk/a08_indicator/a08_target/native_view.cpp')
rows=json.loads((root/'build/compile_commands.json').read_text())
suffix='/firmware/application/external/metronome/ui_metronome.cpp'
matches=[r for r in rows if r['file'].endswith(suffix)]
assert len(matches)==1, 'expected unique stock external app compile command'
row=matches[0]
args=row.get('arguments') or shlex.split(row['command'])
cwd=pathlib.Path(row['directory'])
old=(cwd/pathlib.Path(row['file'])).resolve()
assert str(old)=='/havoc'+suffix and args.count('-o')==1 and args.count('-c')==1
assert '-mcpu=cortex-m0' in args and '-DPRALINE' in args
assert not any(a=='-flto' or a.startswith('-flto=') for a in args)
assert not any(a in args for a in ('-MD','-MMD','-MF','-MT','-MQ'))
indices=[i for i,a in enumerate(args) if not a.startswith('-') and (cwd/pathlib.Path(a)).resolve()==old]
assert len(indices)==1
args[indices[0]]=str(src)
obj=out/'native_view.o'
args[args.index('-o')+1]=str(obj)
args+=['-fstack-usage']
(out/'compile.json').write_text(json.dumps({'reference':row,'command':args,'source_sha256':hashlib.sha256(src.read_bytes()).hexdigest()},indent=2))
subprocess.run(args,cwd=cwd,check=True)
for tool,flags,name in [('arm-none-eabi-size',['-A'],'sections'),('arm-none-eabi-nm',['-u'],'imports'),('arm-none-eabi-readelf',['-A'],'attributes'),('arm-none-eabi-objdump',['-dr'],'disassembly')]:
    data=subprocess.check_output([tool,*flags,str(obj)],text=True)
    (out/(name+'.txt')).write_text(data)
    if name!='disassembly':print(data)
print('NATIVE_VIEW_ARM_OBJECT_PASS',hashlib.sha256(obj.read_bytes()).hexdigest())

# The existing native bridge is compiled as M4 only, using the SDK command.
# Neither processor image nor hardware is executed by this diagnostic.
src=pathlib.Path('/sdk/a08_indicator/a08_target/native_capture_probe.cpp')
suffix='/firmware/baseband/proc_audio_beep.cpp'
matches=[r for r in rows if r['file'].endswith(suffix)]
assert len(matches)==1, 'expected unique stock M4 compile command'
row=matches[0]
args=row.get('arguments') or shlex.split(row['command'])
cwd=pathlib.Path(row['directory'])
old=(cwd/pathlib.Path(row['file'])).resolve()
assert str(old)=='/havoc'+suffix and args.count('-o')==1 and args.count('-c')==1
assert '-mcpu=cortex-m4' in args and '-DPRALINE' in args
assert '-mfloat-abi=hard' in args and '-mfpu=fpv4-sp-d16' in args
assert not any(a=='-flto' or a.startswith('-flto=') for a in args)
assert not any(a in args for a in ('-MD','-MMD','-MF','-MT','-MQ'))
indices=[i for i,a in enumerate(args) if not a.startswith('-') and (cwd/pathlib.Path(a)).resolve()==old]
assert len(indices)==1
args[indices[0]]=str(src)
obj=out/'native_capture_probe.o'
args[args.index('-o')+1]=str(obj)
args+=['-fstack-usage','-I/core_pin']
(out/'m4_compile.json').write_text(json.dumps({'reference':row,'command':args,'source_sha256':hashlib.sha256(src.read_bytes()).hexdigest()},indent=2))
subprocess.run(args,cwd=cwd,check=True)
for tool,flags,name in [('arm-none-eabi-size',['-A'],'sections'),('arm-none-eabi-nm',['-u'],'imports'),('arm-none-eabi-readelf',['-A'],'attributes'),('arm-none-eabi-objdump',['-dr'],'disassembly')]:
    data=subprocess.check_output([tool,*flags,str(obj)],text=True)
    (out/('m4_'+name+'.txt')).write_text(data)
    if name!='disassembly':print(data)
print('NATIVE_CAPTURE_ARM_OBJECT_PASS',hashlib.sha256(obj.read_bytes()).hexdigest())

# Compile the native configuration screen with the same pinned M0 SDK flags.
src=pathlib.Path('/sdk/a08_indicator/a08_target/native_profile.cpp')
suffix='/firmware/application/external/metronome/ui_metronome.cpp'
matches=[r for r in rows if r['file'].endswith(suffix)]
assert len(matches)==1
row=matches[0]
args=row.get('arguments') or shlex.split(row['command'])
cwd=pathlib.Path(row['directory'])
old=(cwd/pathlib.Path(row['file'])).resolve()
assert str(old)=='/havoc'+suffix and args.count('-o')==1 and args.count('-c')==1
assert '-mcpu=cortex-m0' in args and '-DPRALINE' in args
indices=[i for i,a in enumerate(args) if not a.startswith('-') and (cwd/pathlib.Path(a)).resolve()==old]
assert len(indices)==1
args[indices[0]]=str(src)
obj=out/'native_profile.o'
args[args.index('-o')+1]=str(obj)
args+=['-fstack-usage']
(out/'profile_compile.json').write_text(json.dumps({'reference':row,'command':args,'source_sha256':hashlib.sha256(src.read_bytes()).hexdigest()},indent=2))
subprocess.run(args,cwd=cwd,check=True)
for tool,flags,name in [('arm-none-eabi-size',['-A'],'sections'),('arm-none-eabi-nm',['-u'],'imports'),('arm-none-eabi-readelf',['-A'],'attributes'),('arm-none-eabi-objdump',['-dr'],'disassembly')]:
    data=subprocess.check_output([tool,*flags,str(obj)],text=True)
    (out/('profile_'+name+'.txt')).write_text(data)
    if name!='disassembly':print(data)
print('NATIVE_PROFILE_ARM_OBJECT_PASS',hashlib.sha256(obj.read_bytes()).hexdigest())

# Compile stock-audio backend against the same exact SDK M4 command.
src=pathlib.Path('/sdk/a08_indicator/a08_target/native_audio.cpp')
suffix='/firmware/baseband/proc_audio_beep.cpp'
matches=[r for r in rows if r['file'].endswith(suffix)]
assert len(matches)==1
row=matches[0]
args=row.get('arguments') or shlex.split(row['command'])
cwd=pathlib.Path(row['directory'])
old=(cwd/pathlib.Path(row['file'])).resolve()
assert str(old)=='/havoc'+suffix and args.count('-o')==1 and args.count('-c')==1
assert '-mcpu=cortex-m4' in args and '-DPRALINE' in args and '-mfloat-abi=hard' in args
indices=[i for i,a in enumerate(args) if not a.startswith('-') and (cwd/pathlib.Path(a)).resolve()==old]
assert len(indices)==1
args[indices[0]]=str(src)
obj=out/'native_audio.o'
args[args.index('-o')+1]=str(obj)
args+=['-fstack-usage']
(out/'audio_compile.json').write_text(json.dumps({'reference':row,'command':args,'source_sha256':hashlib.sha256(src.read_bytes()).hexdigest()},indent=2))
subprocess.run(args,cwd=cwd,check=True)
for tool,flags,name in [('arm-none-eabi-size',['-A'],'sections'),('arm-none-eabi-nm',['-u'],'imports'),('arm-none-eabi-readelf',['-A'],'attributes'),('arm-none-eabi-objdump',['-dr'],'disassembly')]:
    data=subprocess.check_output([tool,*flags,str(obj)],text=True)
    (out/('audio_'+name+'.txt')).write_text(data)
    if name!='disassembly':print(data)
print('NATIVE_AUDIO_ARM_OBJECT_PASS',hashlib.sha256(obj.read_bytes()).hexdigest())

# Exact SDK binding and transaction/display imports, both processor flag sets.
for core,suffix in [('m0','/firmware/application/external/metronome/ui_metronome.cpp'),('m4','/firmware/baseband/proc_audio_beep.cpp')]:
    src=pathlib.Path('/sdk/a08_indicator/a08_target/native_ipc.cpp')
    matches=[r for r in rows if r['file'].endswith(suffix)]
    assert len(matches)==1
    row=matches[0]
    args=row.get('arguments') or shlex.split(row['command'])
    cwd=pathlib.Path(row['directory'])
    old=(cwd/pathlib.Path(row['file'])).resolve()
    assert str(old)=='/havoc'+suffix and args.count('-o')==1 and args.count('-c')==1
    assert '-mcpu=cortex-'+core in args and '-DPRALINE' in args
    indices=[i for i,a in enumerate(args) if not a.startswith('-') and (cwd/pathlib.Path(a)).resolve()==old]
    assert len(indices)==1
    args[indices[0]]=str(src)
    obj=out/('native_ipc_'+core+'.o')
    args[args.index('-o')+1]=str(obj)
    args+=['-fstack-usage','-I/core_pin']
    (out/('ipc_'+core+'_compile.json')).write_text(json.dumps({'reference':row,'command':args,'source_sha256':hashlib.sha256(src.read_bytes()).hexdigest()},indent=2))
    subprocess.run(args,cwd=cwd,check=True)
    for tool,flags,name in [('arm-none-eabi-size',['-A'],'sections'),('arm-none-eabi-nm',['-u'],'imports'),('arm-none-eabi-readelf',['-A'],'attributes'),('arm-none-eabi-objdump',['-dr'],'disassembly')]:
        data=subprocess.check_output([tool,*flags,str(obj)],text=True)
        (out/('ipc_'+core+'_'+name+'.txt')).write_text(data)
        if name!='disassembly':print(data)
    print('NATIVE_IPC_ARM_OBJECT_PASS',core,hashlib.sha256(obj.read_bytes()).hexdigest())

# Native root and external app entry as a single M0 TU; source-local IPA flags.
src=pathlib.Path('/sdk/a08_indicator/a08_target/native_root.cpp')
suffix='/firmware/application/external/metronome/ui_metronome.cpp'
matches=[r for r in rows if r['file'].endswith(suffix)]
assert len(matches)==1
row=matches[0]
args=row.get('arguments') or shlex.split(row['command'])
cwd=pathlib.Path(row['directory'])
old=(cwd/pathlib.Path(row['file'])).resolve()
assert str(old)=='/havoc'+suffix and args.count('-o')==1 and args.count('-c')==1
assert '-mcpu=cortex-m0' in args and '-DPRALINE' in args
indices=[i for i,a in enumerate(args) if not a.startswith('-') and (cwd/pathlib.Path(a)).resolve()==old]
assert len(indices)==1
args[indices[0]]=str(src)
obj=out/'native_root.o'
args[args.index('-o')+1]=str(obj)
args+=['-fstack-usage','-fno-ipa-cp','-fno-ipa-sra','-fno-partial-inlining','-I/core_pin']
(out/'root_compile.json').write_text(json.dumps({'reference':row,'command':args,'source_sha256':hashlib.sha256(src.read_bytes()).hexdigest()},indent=2))
subprocess.run(args,cwd=cwd,check=True)
for tool,flags,name in [('arm-none-eabi-size',['-A'],'sections'),('arm-none-eabi-nm',['-u'],'imports'),('arm-none-eabi-readelf',['-A'],'attributes'),('arm-none-eabi-objdump',['-dr'],'disassembly')]:
    data=subprocess.check_output([tool,*flags,str(obj)],text=True)
    (out/('root_'+name+'.txt')).write_text(data)
    if name!='disassembly':print(data)
assert '.external_app.app_neptun_indicator.application_information' in (out/'root_sections.txt').read_text()
print('NATIVE_ROOT_ARM_OBJECT_PASS',hashlib.sha256(obj.read_bytes()).hexdigest())
