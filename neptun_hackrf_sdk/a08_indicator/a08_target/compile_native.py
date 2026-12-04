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
