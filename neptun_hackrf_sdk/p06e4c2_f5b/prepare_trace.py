#!/usr/bin/env python3
from pathlib import Path
import subprocess, shutil
root=Path('mayhem'); sdk=Path(__file__).resolve().parent
wire=sdk.parent/'p06e4c2_f5a/trace_wire.hpp'
bb=root/'firmware/baseband'; m0=root/'firmware/application/external/neptun_ui_lab'
assert subprocess.check_output(['git','hash-object',str(wire)],text=True).strip()=='3f297e150589197c59c95fd01b3786b8afde4f67'
assert subprocess.check_output(['git','-C',str(root),'hash-object','firmware/baseband/debug.cpp'],text=True).strip()=='8e834d53c4391d7c4d13ad807047f2f23ef054da'
assert (bb/'proc_neptun_memory.cpp').read_bytes()==(sdk.parent/'p06e4c2/proc_neptun_memory.cpp').read_bytes()
assert (m0/'main.cpp').read_bytes()==(sdk/'main.cpp').read_bytes()
for d in (bb,m0):
    assert not (d/'trace_wire.hpp').exists()
    shutil.copyfile(wire,d/'trace_wire.hpp')
assert not (bb/'producer.hpp').exists()
shutil.copyfile(sdk/'producer.hpp',bb/'producer.hpp')
shutil.copyfile(sdk/'proc_neptun_memory.cpp',bb/'proc_neptun_memory.cpp')
p=bb/'CMakeLists.txt'; s=p.read_text(); anchor='DeclareTargets(NME2 neptun_memory)'
assert s.count(anchor)==1 and '--wrap=update_performance_counters' not in s
p.write_text(s.replace(anchor,anchor+'\ntarget_link_libraries(baseband_neptun_memory.elf -Wl,--wrap=update_performance_counters)'))
# Enumerate ALL direct union and initialization references in pinned tracked sources.
result=subprocess.run(['git','-C',str(root),'grep','-n','-I','-E','bb_data|init_message_queues','--','firmware'],text=True,capture_output=True,check=True)
Path('evidence/F5B_union_users.txt').write_text(result.stdout)
headers={line.split(':',1)[0] for line in result.stdout.splitlines() if 'bb_data' in line and line.split(':',1)[0].startswith(('firmware/baseband/','firmware/common/')) and Path(line.split(':',1)[0]).suffix in ('.h','.hpp','.hh','.hxx')}
assert headers=={'firmware/common/portapack_shared_memory.hpp'},headers
Path('evidence/F5B_m4_registration.diff').write_text(subprocess.check_output(['git','-C',str(root),'diff','--','firmware/baseband/CMakeLists.txt'],text=True))
print('F5B_TARGET_LOCAL_PREPARED; M0 READ ONLY; COLD BOOT ONLY')
