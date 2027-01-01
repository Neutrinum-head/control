"""Object-only diagnostics in the pinned build container. Never link these."""
from pathlib import Path
import sys, shlex, subprocess, json, tempfile, hashlib

root=Path('/havoc')
out=Path('/diag')
rows=[x for x in json.loads((root/'build/compile_commands.json').read_text())
      if x['file'].endswith('/external/neptun_ui_lab/main.cpp')]
if len(rows)!=1: raise RuntimeError('single candidate TU required')
r=rows[0]
args=r.get('arguments') or shlex.split(r['command'])
if '-mcpu=cortex-m0' not in args or '-DPRALINE' not in args or '-c' not in args or args.count('-o')!=1:
    raise RuntimeError('unexpected M0 command')
variants={
    'control': [],
    'inline_limit':['-finline-limit=12'],
    'shared_cold':['-fno-inline-functions-called-once'],
    'prologue':['-fno-shrink-wrap','-fno-split-wide-types'],
    'const':['-fmerge-constants','-fno-tree-loop-im'],
    'tail':['-fcrossjumping','-fipa-icf-functions','-ftree-tail-merge','-fno-guess-branch-probability'],
}
results=[]
with tempfile.TemporaryDirectory() as tmp:
    for name,flags in variants.items():
        dest=Path(tmp)/(name+'.o')
        cmd=list(args)
        cmd[cmd.index('-o')+1]=str(dest)
        cmd+=flags
        subprocess.run(cmd,cwd=r['directory'],check=True)
        raw=subprocess.check_output(['arm-none-eabi-size','-A',str(dest)]).decode()
        parts=[line.split() for line in raw.splitlines() if line.startswith('.')]
        sizes={k:sum(int(row[1]) for row in parts if row[0].startswith(k))
               for k in ['.text','.rodata','.data','.bss']}
        sizes.update(name=name,flags=flags,sha256=hashlib.sha256(dest.read_bytes()).hexdigest())
        results.append(sizes)
        print(name,sizes,flush=True)
        (out/('trial_'+name+'.txt')).write_text(raw)
(out/'size_trials.json').write_text(json.dumps(results,indent=2))
