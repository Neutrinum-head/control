#!/usr/bin/env python3
from pathlib import Path
import subprocess, shutil
root=Path('mayhem'); sdk=Path(__file__).resolve().parent
wire=sdk.parent/'p06e4c2_f5a/trace_wire.hpp'
bb=root/'firmware/baseband'; m0=root/'firmware/application/external/neptun_ui_lab'
assert subprocess.check_output(['git','hash-object',str(wire)],text=True).strip()=='3f297e150589197c59c95fd01b3786b8afde4f6_f17'
assert subprocess.check_output(['git','-C',str(root),'hash-object','firmware/baseband/debug.cpp'],text=True).strip()=='8e834d53c4391d7c4d13ad807047f2f23ef054da'
assert subprocess.check_output(['git','-C',str(root),'hash-object','firmware/common/performance_counter.cpp'],text=True).strip()=='aca456f41e62a86257fa9b44feaeb117339f2239'
assert subprocess.check_output(['git','-C',str(root),'hash-object','firmware/chibios/os/kernel/src/chsys.c'],text=True).strip()=='2bc3110a8371df222631c6052ae868bc75525af3'
assert subprocess.check_output(['git','-C',str(root),'hash-object','firmware/chibios/os/kernel/include/chschd.h'],text=True).strip()=='dff7580ac459b7924fa7ac744db3abacd60ebf79'
assert subprocess.check_output(['git','-C',str(root),'hash-object','firmware/chibios/os/kernel/include/chthreads.h'],text=True).strip()=='d8758029ab277cbad614e13eff503ca104c45219'
assert subprocess.check_output(['git','-C',str(root),'hash-object','firmware/baseband/chconf.h'],text=True).strip()=='5bb8ce7abece529c2f00318196fea8b5fcc9680d'
assert subprocess.check_output(['git','-C',str(root),'hash-object','firmware/chibios/os/kernel/include/ch.h'],text=True).strip()=='d3439e3b5fae8e07b33970f6d60bae3b20eb671a'
assert (bb/'proc_neptun_memory.cpp').read_bytes()==(sdk.parent/'p06e4c2/proc_neptun_memory.cpp').read_bytes()
assert (m0/'main.cpp').read_bytes()==(sdk/'main.cpp').read_bytes()
for d in (bb,m0):
    assert not (d/'trace_wire.hpp').exists()
    shutil.copyfile(wire,d/'trace_wire.hpp')
assert not (bb/'producer.hpp').exists()
shutil.copyfile(sdk/'producer.hpp',bb/'producer.hpp')
assert not (bb/'idle_cpu.hpp').exists()
shutil.copyfile(sdk/'idle_cpu.hpp',bb/'idle_cpu.hpp')
shutil.copyfile(sdk/'proc_neptun_memory.cpp',bb/'proc_neptun_memory.cpp')
p=bb/'CMakeLists.txt'; s=p.read_text(); anchor='DeclareTargets(NME2 neptun_memory)'
assert s.count(anchor)==1 and '--wrap=update_performance_counters' not in s
p.write_text(s.replace(anchor,anchor+'\ntarget_link_libraries(baseband_neptun_memory.elf -Wl,--wrap=update_performance_counters)'))
# Enumerate ALL direct union and initialization references in pinned tracked sources.
result=subprocess.run(['git','-C',str(root),'grep','-n','-I','-E','bb_data|init_message_queues','--','firmware'],text=True,capture_output=True,check=True)
Path('evidence/F6-F1_union_users.txt').write_text(result.stdout)
headers={line.split(':',1)[0] for line in result.stdout.splitlines() if 'bb_data' in line and line.split(':',1)[0].startswith(('firmware/baseband/','firmware/common/')) and Path(line.split(':',1)[0]).suffix in ('.h','.hpp','.hh','.hxx')}
assert headers=={'firmware/common/portapack_shared_memory.hpp'},headers
Path('evidence/F6-F1_m4_registration.diff').write_text(subprocess.check_output(['git','-C',str(root),'diff','--','firmware/baseband/CMakeLists.txt'],text=True))
print('F6-F1_TARGET_LOCAL_PREPARED; M0 READ ONLY; COLD BOOT ONLY')
