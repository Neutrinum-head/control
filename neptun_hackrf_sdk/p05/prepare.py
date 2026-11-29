#!/usr/bin/env python3
"""Register only the neutral UI Lab in the pinned upstream checkout."""
from pathlib import Path
import hashlib, re, subprocess, sys
root=Path('mayhem')
ref=Path('reference/mayhem/build/firmware')
def sha(p): return hashlib.sha256(p.read_bytes()).hexdigest()
def require(ok,msg):
    if not ok: raise RuntimeError(msg)
require(sha(ref/'application/application.elf')=='240e6a878373fa6b747864a62db08d1ea1e4ea0b89260faa9af25987ea4eeeab','Wrong reference ELF')
require(sha(ref/'portapack-mayhem-firmware.bin')=='e681dfcd21ae4b9fc48f9c16fa47a08e8371b8a1042e0c9a4ad4513d13dc5c9f','Wrong reference firmware')
def git(*args): return subprocess.check_output(['git','-C',str(root),*args],text=True)
require(git('rev-parse','HEAD').strip()=='834076356ef40c1cd5160a920ce6d912e83db427','Wrong upstream revision')
require(not git('status','--porcelain').strip(),'Source not clean')
ext=root/'firmware/application/external'
d=ext/'neptun_ui_lab'
d.mkdir()
source=(Path(sys.argv[1]) if len(sys.argv)==2 else Path(__file__).with_name('main.cpp')).read_bytes()
(d/'main.cpp').write_bytes(source)
(d/'tier.txt').write_text('0\n')
p=ext/'external.cmake'; s=p.read_text()
for key,entry in [('EXTCPPSRC','external/neptun_ui_lab/main.cpp'),('EXTAPPLIST','neptun_ui_lab')]:
    s,n=re.subn(r'(set\('+key+r'\s*\n)',lambda m:m.group(1)+'\t'+entry+'\n',s)
    require(n==1,'Expected unique CMake list '+key)
p.write_text(s)
subprocess.run(['python3',str(root/'tools/update_external_tier_ld.py')],check=True)
subprocess.run(['python3',str(root/'tools/update_external_tier_ld.py'),'--check'],check=True)
changes=git('status','--porcelain')
allowed={'firmware/application/external/external.cmake','firmware/application/external/external_tier0.ld','firmware/application/external/external_tier1.ld','firmware/application/external/external_tier2.ld','firmware/application/external/neptun_ui_lab/'}
require(all(l[3:] in allowed for l in changes.splitlines()),'Unexpected source changes: '+changes)
out=Path('evidence');out.mkdir(exist_ok=True)
(out/'source_changes.txt').write_text(changes)
(out/'main.cpp').write_bytes(source)
