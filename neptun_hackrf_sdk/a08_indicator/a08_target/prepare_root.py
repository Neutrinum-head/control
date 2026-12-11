#!/usr/bin/env python3
"""Register the internal RC1 root in the disposable pinned SDK checkout."""
from pathlib import Path
import hashlib, re, subprocess, shutil, os, json
root=Path("mayhem")
source=Path(__file__).resolve().parent
role=os.environ.get("NEPTUN_BUILD_ROLE","indicator")
assert role in ("indicator","rf_cal")
prefix="#define NEPTUN_RF_CAL_ROLE 1\n" if role=="rf_cal" else ""
Path("evidence/build_role.json").write_text(json.dumps({"role":role,"separate_sdk_checkout":True,"shared_tag":"NIN1","release_allowed":False},indent=2)+"\n")
print("NEPTUN_SEPARATE_PPMA_ROLE",role)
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
(d/"main.cpp").write_text(prefix+(source/"native_root.cpp").read_text().replace('#include "local_button.cpp"','#include "/sdk/a08_indicator/a08_target/local_button.cpp"').replace('#include "native_view.cpp"','#include "/sdk/a08_indicator/a08_target/native_view.cpp"').replace('#include "native_profile.cpp"','#include "/sdk/a08_indicator/a08_target/native_profile.cpp"'))
subprocess.run(["python3",str(root/"tools/update_external_tier_ld.py")],check=True)
# CMake regenerates the tiers on every configure. Patch only the new app
# block in the disposable SDK generator, never stock app regions or limits.
generator=root/"tools/update_external_tier_ld.py"
tiers=[ext/f"external_tier{i}.ld" for i in range(3)]
before={p:p.read_text() for p in tiers}
g=generator.read_text()
anchor='        text, count = generate(tier, order, apps, wildcard)\n'
assert g.count(anchor)==1
patch=(
    '        end = "    } > ram_external_app_neptun_indicator\\n"\n'
    '        if end in text:\n'
    '            assert text.count(end) == 1\n'
    '            text = text.replace(end, "        . = ALIGN(4);\\n" + end)\n'
)
generator.write_text(g.replace(anchor,anchor+patch))
subprocess.run(["python3",str(generator)],check=True)
end="    } > ram_external_app_neptun_indicator\n"
for p in tiers:
    original=before[p]
    assert original.count(end)==1
    assert p.read_text()==original.replace(end,"        . = ALIGN(4);\n"+end),p
subprocess.run(["python3",str(generator),"--check"],check=True)
Path("evidence/root_alignment_generator.diff").write_text(git("diff","--","tools/update_external_tier_ld.py"))
print("A08_LINKER_TAIL_ALIGNMENT_ONLY")

changes=git("status","--porcelain")
allowed={"tools/update_external_tier_ld.py","firmware/application/external/external.cmake","firmware/application/external/external_tier0.ld","firmware/application/external/external_tier1.ld","firmware/application/external/external_tier2.ld","firmware/application/external/neptun_indicator/"}
assert all(l[3:] in allowed for l in changes.splitlines()),changes
Path("evidence/root_registration.txt").write_text(changes)
print("RC1_REGISTERED_COMBINED_ROOT")
