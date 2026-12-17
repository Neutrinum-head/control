#!/usr/bin/env python3
"""HP03 preparation-only fix, preserving the original source archive and path gate."""
import hashlib
from pathlib import Path
import sys

def require(ok, message):
    if not ok:
        raise SystemExit(message)

def selftest():
    allowed = {"firmware/application/external/external.cmake",
               "firmware/baseband/proc_hunter_pro.cpp"}
    raw = " M firmware/application/external/external.cmake\n?? firmware/baseband/proc_hunter_pro.cpp\n"
    def gate(status):
        return all(line[3:] in allowed for line in status.splitlines())
    require(not gate(raw.strip()), "old failure not reproduced")
    require(gate(raw.rstrip("\r\n")), "allowed path rejected")
    require(not gate((raw+" M firmware/common/message.hpp\n").rstrip("\r\n")),
            "unexpected tracked path accepted")
    require(not gate((raw+"?? firmware/baseband/foreign.cpp\n").rstrip("\r\n")),
            "unexpected untracked path accepted")
    print("HP03_STATUS_PARSER_REGRESSION_PASS")

selftest()
require(len(sys.argv) == 2, "expected exact extracted preparation script")
p = Path(sys.argv[1])
raw = p.read_bytes()
require(hashlib.sha256(raw).hexdigest() ==
        "56a93cf7e07b1f3ca82ecdf87dbf8f0ac63d35c5da972bc5b3a52ad48520a5f4",
        "unexpected original preparation script")
old = b"text=True).strip()"
new = b'text=True).rstrip("\\r\\n")'
require(raw.count(old)==1, "unexpected edit count")
patched = raw.replace(old,new)
compile(patched, str(p), "exec")
p.write_bytes(patched)
print("HP03_PREPARATION_PATCH_SHA256", hashlib.sha256(patched).hexdigest())
