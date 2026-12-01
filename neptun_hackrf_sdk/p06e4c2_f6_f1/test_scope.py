#!/usr/bin/env python3
import tempfile,pathlib as p,json
import trace_gate as g
with tempfile.TemporaryDirectory() as d:
    r=p.Path(d); bb=r/'firmware/baseband';bb.mkdir(parents=True);build=r/'build';build.mkdir()
    link=build/'baseband_neptun_memory.elf.dir';link.mkdir();(link/'link.txt').write_text('cc -Wl,--wrap=update_performance_counters')
    rows=[]
    for name,target in [('debug.cpp','baseband_shared.dir'),('proc_neptun_memory.cpp','baseband_neptun_memory.elf.dir'),('other.cpp','baseband_shared.dir')]:
        (bb/name).write_text('bb_data' if name!='other.cpp' else 'no access')
        rows.append({'directory':'/havoc/build/firmware/baseband','file':'/havoc/firmware/baseband/'+name,'command':'cc -o CMakeFiles/'+target+'/'+name+'.o'})
    (build/'compile_commands.json').write_text(json.dumps(rows));g.scope(r)
    (bb/'other.cpp').write_text('bb_data')
    try:g.scope(r)
    except AssertionError:print('NEGATIVE EXTRA WRITER PASS')
    else:raise AssertionError('accepted extra direct reference')
    (bb/'other.cpp').write_text('no access'); (build/'link.txt').write_text('cc -Wl,--wrap=update_performance_counters')
    try:g.scope(r)
    except AssertionError:print('NEGATIVE EXTRA WRAP PASS')
    else:raise AssertionError('accepted extra wrap')
print('F6-F1 SCOPE HOST PASS: 3 checks')
