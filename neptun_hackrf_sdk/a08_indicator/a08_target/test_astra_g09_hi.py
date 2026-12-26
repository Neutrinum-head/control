#!/usr/bin/env python3
"""Compile actual scale editor branch under HOST/UBSan + pinned prior-wire fixture."""
from pathlib import Path
import subprocess,tempfile,sys
t=Path(__file__).resolve().parent
core=Path(sys.argv[1]).resolve()
base=Path(sys.argv[2]).resolve()/'neptun_hackrf_sdk/a08_indicator/a08_target'
s=(t/'rf_menu.hpp').read_text();p=s.index('            if(n<=16){',s.index('bool field_io('));i=s.index('{',p)+1;depth=1
while depth:
 depth+=(s[i]=='{')-(s[i]=='}');i+=1
assert 'cal::edit_endpoint(n<14?s.avg_scale:s.act_scale,(n&1)!=0,delta);' in s[p:i]
assert 'cal::display_db10(value,n!=16,q)' in s[p:i]
root=(t/'native_root.cpp').read_text()
assert 'cal::zero_two(e.avg_scale,zero_.channels[j].avg)' in root and 'cal::zero_two(e.act_scale,zero_.channels[j].act)' in root
with tempfile.TemporaryDirectory() as d:
 tmp=Path(d);(tmp/'g09_scale.inc').write_text(s[p:i]);f=tmp/'main.cpp';f.write_bytes((t/'test_astra_g09_hi.cpp').read_bytes())
 def compile_run(name,header,defs,flags,wire=False):
  exe=tmp/name
  subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',*flags,*defs,'-I'+str(header),'-I'+str(core),'-I'+str(tmp),str(f),'-o',str(exe)],check=True)
  print(name,flush=True);subprocess.run([str(exe)],check=True)
  if wire:return subprocess.check_output([str(exe),'--wire'])
 for mode,flags in [('HOST',['-O2']),('UBSan',['-O1','-fsanitize=undefined','-fno-sanitize-recover=all'])]:
  common=['-DNEPTUN_INDICATOR_WIRE_V1=1']
  old=compile_run('legacy-'+mode,base,common+['-DG09_LEGACY_WIRE=1'],flags,True)
  g09=compile_run('g09-'+mode,t,common,flags,True)
  m0=compile_run('g09-m0-numeric-'+mode,t,common+['-DNEPTUN_A09_M0_NUMERIC=1'],flags,True)
  assert old==g09==m0 and len(old)>0
  compile_run('rf-cal-'+mode,t,['-DNEPTUN_RF_CAL_ROLE=1'],flags)
  print('G09_LEGACY_PROFILE_WIRE_BYTE_IDENTICAL',len(old),mode,flush=True)
