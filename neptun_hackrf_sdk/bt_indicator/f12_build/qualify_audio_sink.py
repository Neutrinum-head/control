#!/usr/bin/env python3
"""Compile the actual M4 PCM sink using the qualified native TU command, not a mock SDK."""
import pathlib, json, subprocess
from native_build_orchestration import inventory, stack_rows, signature, require, sha, output, command
P=pathlib.Path
root=P('/havoc'); sdk=P('/sdk'); evidence=P('/evidence/f12')
r=inventory(root)['M4']; a=r['args'].copy(); cwd=P(r['cwd'])
source=sdk/'f12_build/audio_sink_probe.cpp'; obj=evidence/'audio_sink.o'; su=obj.with_suffix('.su')
match=[i for i,x in enumerate(a) if not x.startswith('-') and (cwd/P(x)).resolve()==P(r['src'])]
require(len(match)==1,'unique native source operand required')
require(not obj.exists() and not su.exists(),'stale audio probe')
a[match[0]]=str(source); a[a.index('-o')+1]=str(obj); a.extend(['-I'+str(sdk),'-fstack-usage'])
subprocess.run(a,cwd=cwd,check=True)
frames=stack_rows(su,384); sig=signature(obj)
dis=command(['arm-none-eabi-objdump','-dr',str(obj)])
require('f12_native_audio_submit' in dis and 'f12_native_audio_feed' in dis and 'dmb' in dis and 'dsb' in dis,'missing native functions or barriers')
(evidence/'audio_sink_disasm.txt').write_text(dis)
report=output(evidence/'audio_sink.json',{'status':'AUDIO_NATIVE_OBJECT_PASS','command':a,'object_sha256':sha(obj),'sources':{n:sha(sdk/n) for n in ['f12_audio_sink_m4.hpp','f12_audio_session.hpp','f12_pcm_blocks.hpp','f12_host/f12_audio_causal.hpp','f12_build/audio_sink_probe.cpp']},'frames':frames,'allocated_bytes':sum(x[2] for x in sig['sections'].values()),'scope':'compile-only finite TX2 sink; not linked, not executed, no physical lifecycle or uninterrupted playback claim'})
print(json.dumps(report,indent=2))
