#!/usr/bin/env python3
"""Verify linked M4 image against the existing qualified ELF reconstruction."""
import hashlib,json,subprocess,sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/"p06e4a"))
import validate_m4_baseline as m4
root=Path("mayhem/build/firmware/baseband")
elf=root/"baseband_neptun_indicator.elf"
blob=root/"NIN1.bin"
image,_=m4.inspect_elf(elf.read_bytes())
assert image==blob.read_bytes(),"linked image vs binary mismatch"
symbols=m4.read_symbols(subprocess.check_output(["readelf","-sW",str(elf)],text=True))
heap,static=m4.layout(symbols)
report={"status":"A08_M4_LINKED_IMAGE_PASS","image_bytes":len(image),
 "m4_nominal_heap":heap,"m4_static_ram":static,"sha256":hashlib.sha256(image).hexdigest(),
 "scope":"external-only M4; no deployable combined RC1 or physical test"}
Path("evidence/m4_linked.json").write_text(json.dumps(report,indent=2)+"\n")
print(json.dumps(report,indent=2))
