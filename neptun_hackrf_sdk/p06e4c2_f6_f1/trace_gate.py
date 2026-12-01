#!/usr/bin/env python3
import json,pathlib as p,re,shlex,subprocess,sys

def scope(root):
    db=json.loads((root/'build/compile_commands.json').read_text())
    target='baseband_neptun_memory.elf.dir'; common='baseband_shared.dir'
    rows=[r for r in db if '/firmware/baseband' in r['directory'] and any(x in (r.get('command') or ' '.join(r.get('arguments',[]))) for x in (target,common))]
    assert rows,'missing M4 compilation inventory'
    paths=set()
    for r in rows:
        f=p.Path(r['file']); f=root/f.relative_to('/havoc') if f.is_absolute() else root/'build/firmware/baseband'/f
        f=f.resolve(); assert f.is_file(),str(f)
        if 'bb_data' in f.read_text(errors='replace'):paths.add(f.relative_to(root.resolve()).as_posix())
    assert paths=={'firmware/baseband/debug.cpp','firmware/baseband/proc_neptun_memory.cpp'},paths
    links=[f for f in (root/'build').rglob('link.txt') if '--wrap=update_performance_counters' in f.read_text(errors='replace')]
    assert len(links)==1 and target in str(links[0]),links
    print(json.dumps({'status':'F6-F1_DIRECT_SOURCE_SCOPE_PASS','m4_direct_users':sorted(paths),'target_tus':len(rows),'wrap_link':str(links[0]),'scope':'direct source references; no proof of indirect or runtime ownership'},indent=2))

def arm():
    root=p.Path('/havoc');out=p.Path('/evidence')
    db=json.loads((root/'build/compile_commands.json').read_text())
    rows=[r for r in db if r['file'].endswith('/firmware/baseband/proc_neptun_memory.cpp')]
    assert len(rows)==1
    r=rows[0];args=r.get('arguments') or shlex.split(r['command'])
    assert '-mcpu=cortex-m4' in args and args.count('-o')==1 and args.count('-c')==1
    assert not any(x in args for x in ('-MD','-MMD','-MF','-MT','-MQ'))
    args[args.index('-o')+1]=str(out/'trace_m4.o');args.append('-fstack-usage')
    (out/'trace_m4_command.json').write_text(json.dumps(args,indent=2)+'\n')
    subprocess.run(args,cwd=r['directory'],check=True)
    su=list(out.glob('*.su'));assert len(su)==1,su
    lines=su[0].read_text().splitlines();assert lines
    frames=[]
    for line in lines:
        name,n,kind=line.rsplit('\t',2)
        assert kind=='static' and int(n)<=384,line
        frames.append((name,int(n)))
    assert any('__wrap_update_performance_counters' in name for name,_ in frames),frames
    print(json.dumps({'status':'F6-F1_M4_FRAME_GATE_PASS','max_single_frame':max(n for _,n in frames),'limit':384,'scope':'individual static frame only, not complete ISR nesting or timing'},indent=2))

def linked():
    out=p.Path('/evidence'); f=p.Path('/havoc/build/firmware/baseband/baseband_neptun_memory.elf')
    dis=subprocess.check_output(['arm-none-eabi-objdump','-d','--disassemble=chSysTimerHandlerI',str(f)],text=True)
    (out/'F6-F1_tick_disasm.txt').write_text(dis)
    assert re.search(r'\bb(?:l)?(?:\.w)?\s+[^\n]*<__wrap_update_performance_counters>',dis),dis
    all_dis=subprocess.check_output(['arm-none-eabi-objdump','-d',str(f)],text=True)
    (out/'F6-F1_m4_disasm.txt').write_text(all_dis)
    assert 'dmb' in all_dis
    symbols=subprocess.check_output(['arm-none-eabi-nm','-S','--defined-only',str(f)],text=True)
    (out/'F6-F1_m4_symbols.txt').write_text(symbols)
    for name in ('_idle_thread_wa','rlist'):
        assert any(line.split()[-1]==name for line in symbols.splitlines() if line.split()),name
    print('F6-F1_LINKED_TICK_WRAP_PASS')

if __name__=='__main__':
    assert len(sys.argv)==2
    if sys.argv[1]=='scope':scope(p.Path('mayhem'))
    elif sys.argv[1]=='arm':arm()
    elif sys.argv[1]=='linked':linked()
    else:raise ValueError(sys.argv[1])
