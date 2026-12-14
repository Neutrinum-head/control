#!/usr/bin/env python3
import pathlib,json,shlex,subprocess
root=pathlib.Path('/havoc')
out=pathlib.Path('/evidence')
rows=json.loads((root/'build/compile_commands.json').read_text())
for name,suffix,cpu in [('native_m0','/firmware/application/external/metronome/ui_metronome.cpp','cortex-m0'),('native_m4','/firmware/baseband/proc_audio_beep.cpp','cortex-m4')]:
 matches=[r for r in rows if r['file'].endswith(suffix)]
 assert len(matches)==1
 row=matches[0];cwd=pathlib.Path(row['directory'])
 args=row.get('arguments') or shlex.split(row['command'])
 old=(cwd/pathlib.Path(row['file'])).resolve()
 indices=[i for i,a in enumerate(args) if not a.startswith('-') and (cwd/pathlib.Path(a)).resolve()==old]
 assert len(indices)==1 and '-mcpu='+cpu in args and '-DPRALINE' in args
 args[indices[0]]='/sdk/core_02b/'+name+'.cpp'
 obj=out/(name+'.o')
 args[args.index('-o')+1]=str(obj)
 args+=['-fstack-usage']
 subprocess.run(args,cwd=cwd,check=True)
 for tool,flags,key in [('size',['-A'],'size'),('nm',['-u'],'imports'),('readelf',['-A'],'attributes'),('objdump',['-dr'],'disassembly')]:
  data=subprocess.check_output(['arm-none-eabi-'+tool,*flags,str(obj)],text=True)
  (out/(name+'.'+key)).write_text(data)
  if key!='disassembly':print(data)
 print('CORE_NATIVE_COMPILE_PASS',name)
