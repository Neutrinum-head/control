#!/usr/bin/env python3
"""NEPTUN P02 read-only ELF layout audit; requires GNU readelf, no extra packages.
Equal symbol layout is necessary evidence, not proof of ABI equivalence.
"""
import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

SECTION = re.compile(r'^\s*\[\s*(\d+)\]\s+(\S+)\s+(\S+)\s+([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+\S+\s+([A-Z]+)\s+\d+\s+\d+\s+\d+\s*$')
SYMBOL = re.compile(r'^\s*\d+:\s+([0-9a-fA-F]+)\s+(\d+)\s+(\S+)\s+(\S+)\s+(\S+)\s+(\S+)\s+(.+?)\s*$')
WATCH = ('memcpy','memmove','memset','_Znwj','_ZdlPv')

def readelf(tool, option, path):
    env = dict(os.environ, LC_ALL='C')
    return subprocess.run([tool, option, str(path)], check=True, capture_output=True, text=True, env=env).stdout

def load(tool, path):
    h=readelf(tool,'-h',path)
    if not all(re.search(s,h) for s in (r'Class:\s+ELF32',r'Data:.*little endian',r'Machine:\s+ARM',r'Type:\s+EXEC')):
        raise ValueError(f'{path}: expected ARM ELF32 little-endian executable')
    by_index={}
    with path.open('rb') as f:
        for line in readelf(tool,'-SW',path).splitlines():
            m=SECTION.match(line)
            if not m: continue
            i,name,typ,addr,off,size,flags=m.groups()
            if 'A' not in flags or name.startswith('.external_app'): continue
            addr,off,size=map(lambda x:int(x,16),(addr,off,size))
            digest=None
            if typ!='NOBITS':
                f.seek(off); data=f.read(size)
                if len(data)!=size: raise ValueError(f'{path}: truncated section {name}')
                digest=hashlib.sha256(data).hexdigest()
            by_index[i]={'name':name,'type':typ,'address':addr,'size':size,'flags':flags,'sha256':digest}
    if not {'.text','.data','.bss'}.issubset(x['name'] for x in by_index.values()):
        raise ValueError(f'{path}: missing required main sections')
    symbols=defaultdict(set)
    for line in readelf(tool,'-sW',path).splitlines():
        m=SYMBOL.match(line)
        if not m: continue
        val,size,typ,bind,vis,ndx,name=m.groups()
        if ndx not in by_index or typ not in ('FUNC','OBJECT','NOTYPE') or name.startswith('$'): continue
        symbols[name].add((int(val,16),int(size),typ,bind,vis,by_index[ndx]['name']))
    if not all(x in symbols for x in WATCH): raise ValueError(f'{path}: required diagnostic symbols missing')
    return {x['name']:x for x in by_index.values()}, {k:sorted(v) for k,v in symbols.items()}

def compare(a,b):
    sa,ya=a; sb,yb=b
    section_delta={k:{'reference':sa.get(k),'candidate':sb.get(k)} for k in sorted(sa.keys()|sb.keys()) if sa.get(k)!=sb.get(k)}
    changed={k:{'reference':ya[k],'candidate':yb[k]} for k in sorted(ya.keys()&yb.keys()) if ya[k]!=yb[k]}
    missing=sorted(ya.keys()-yb.keys()); added=sorted(yb.keys()-ya.keys())
    return {'status':'LAYOUT_MATCH' if not(section_delta or changed or missing or added) else 'LAYOUT_DIFFERENCE',
            'section_differences':section_delta,'symbol_counts':{'reference':len(ya),'candidate':len(yb),'changed':len(changed),'missing':len(missing),'added':len(added)},
            'watch_symbols':{k:{'reference':ya.get(k),'candidate':yb.get(k)} for k in WATCH},
            'changed_symbols':changed,'missing_symbols':missing,'added_symbols':added,
            'limitation':'Only named symbols within allocated main sections and section content/layout compared. This is not ABI certification or a hardware test; reference provenance must be established independently.'}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('reference',type=Path); p.add_argument('candidate',type=Path); p.add_argument('--readelf',default='readelf'); p.add_argument('--output',type=Path)
    args=p.parse_args()
    try:
        report=compare(load(args.readelf,args.reference),load(args.readelf,args.candidate))
        report.update(reference=str(args.reference),candidate=str(args.candidate))
        if args.output:
            with args.output.open('x',encoding='utf-8') as f: json.dump(report,f,indent=2); f.write('\n')
        print(json.dumps({k:v for k,v in report.items() if k not in ('changed_symbols','missing_symbols','added_symbols')},indent=2))
        return 0 if report['status']=='LAYOUT_MATCH' else 1
    except (OSError,ValueError,subprocess.CalledProcessError) as e:
        print('AUDIT BLOCKED: '+str(e),file=sys.stderr); return 2
if __name__=='__main__': sys.exit(main())
