#!/usr/bin/env python3
"""Fail if main M0 firmware has an unrelocated absolute pointer into NEPTUN PPMA."""
import re
import subprocess
import sys
elf=sys.argv[1]
readelf=sys.argv[2] if len(sys.argv)>2 else "arm-none-eabi-readelf"
out=subprocess.check_output([readelf,"-rW",elf],text=True)
m=re.search(r"Relocation section '\.rel\.text'[^\n]*\n(.*?)(?=Relocation section |\Z)",out,re.S)
if not m:
    raise SystemExit("FAIL: cannot locate .rel.text relocations")
bad=[line.strip() for line in m.group(1).splitlines()
     if "R_ARM_ABS32" in line and ".external_app_neptun_mb" in line]
if bad:
    print("FAIL: main .text has absolute pointers into relocatable PPMA code/data:")
    for line in bad: print(line)
    raise SystemExit(1)
print("PASS: no .rel.text absolute relocations into .external_app_neptun_mb")
