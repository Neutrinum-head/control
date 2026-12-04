#!/usr/bin/env python3
"""Register the internal RC1 root in the disposable pinned SDK checkout."""
from pathlib import Path
import hashlib, re, subprocess, shutil
root=Path("mayhem")
source=Path(__file__).resolve().parent
ref=Path("reference/mayhem/build/firmware/application/application.elf")
assert hashlib.sha256(ref.read_bytes()).hexdigest()=="240e6a878373fa6b747864a62db08d1ea1e4ea0b89260faa9af25987ea4eeeab"
def git(*args):
    return subprocess.check_output(["git","-C",str(root),*args],text=True)
assert git("rev-parse","HEAD").strip()=="834076356ef40c1cd5160a920ce6d912e83db427"
assert not git("status","--porcelain").strip()
ext=root/"firmware/application/external"
d=ext/"neptun_indicator"
d.mkdir()
# Preserve relative include paths by referencing the existing mounted tree.
(d/"main.cpp").write_text('#include "/sdk/a08_indicator/a08_target/native_root.cpp"\n')
(d/"tier.txt").write_text("0\n")
p=ext/"external.cmake"
s=p.read_text()
for key,entry in [("EXTCPPSRC","external/neptun_indicator/main.cpp"),("EXTAPPLIST","neptun_indicator")]:
    s,n=re.subn(r"(set\("+key+r"\s*\n)",lambda m:m.group(1)+"\t"+entry+"\n",s)
    assert n==1,key
s+='\nset_source_files_properties(external/neptun_indicator/main.cpp PROPERTIES COMPILE_OPTIONS "-fno-ipa-cp;-fno-ipa-sra;-fno-partial-inlining;-I/core_pin")\n'
p.write_text(s)
# The tier generator scans literal section attributes; use the actual source
# rather than a wrapper, and keep its includes resolvable from the pinned tree.
(d/"main.cpp").write_text((source/"native_root.cpp").read_text().replace('#include "local_button.cpp"','#include "/sdk/a08_indicator/a08_target/local_button.cpp"').replace('#include "native_view.cpp"','#include "/sdk/a08_indicator/a08_target/native_view.cpp"').replace('#include "native_profile.cpp"','#include "/sdk/a08_indicator/a08_target/native_profile.cpp"'))
subprocess.run(["python3",str(root/"tools/update_external_tier_ld.py")],check=True)
subprocess.run(["python3",str(root/"tools/update_external_tier_ld.py"),"--check"],check=True)
changes=git("status","--porcelain")
allowed={"firmware/application/external/external.cmake","firmware/application/external/external_tier0.ld","firmware/application/external/external_tier1.ld","firmware/application/external/external_tier2.ld","firmware/application/external/neptun_indicator/"}
assert all(l[3:] in allowed for l in changes.splitlines()),changes
Path("evidence/root_registration.txt").write_text(changes)
print("RC1_REGISTERED_COMBINED_ROOT")
