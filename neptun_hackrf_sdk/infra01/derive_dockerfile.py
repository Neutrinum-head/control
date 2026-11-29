#!/usr/bin/env python3
"""Generate a narrow transport-only Dockerfile variant from pinned upstream."""
from pathlib import Path
import hashlib
import sys
BASE="ubuntu:noble@sha256:562111b88caa79c71391c0c4d3c2114a7d5c35915c20561fd893cb1e07929e6b"
src=Path(sys.argv[1])
out=Path(sys.argv[2])
s=src.read_text()
def replace_once(a,b):
    global s
    if s.count(a)!=1:
        raise RuntimeError("Unexpected upstream Dockerfile: "+a)
    s=s.replace(a,b)
replace_once("FROM ubuntu:noble\n","FROM "+BASE+"\n")
replace_once("RUN apt-get update \\\n",'''RUN --mount=type=secret,id=apt_ca,required=true,mode=0444 \\
    test -s /run/secrets/apt_ca \\
 && sed -i -e 's|http://archive.ubuntu.com/ubuntu|https://archive.ubuntu.com/ubuntu|g' -e 's|http://security.ubuntu.com/ubuntu|https://security.ubuntu.com/ubuntu|g' /etc/apt/sources.list.d/ubuntu.sources \\
 && grep -q 'https://archive.ubuntu.com/ubuntu' /etc/apt/sources.list.d/ubuntu.sources \\
 && grep -q 'https://security.ubuntu.com/ubuntu' /etc/apt/sources.list.d/ubuntu.sources \\
 && apt-get -o Acquire::https::CaInfo=/run/secrets/apt_ca -o Acquire::Retries=1 -o Acquire::https::Timeout=20 -o APT::Update::Error-Mode=any update \\
''')
replace_once(" && apt-get install -y "," && apt-get -o Acquire::https::CaInfo=/run/secrets/apt_ca -o Acquire::Retries=1 -o Acquire::https::Timeout=20 install -y ")
replace_once(" && wget -O gcc-arm-none-eabi $ARMBINURL"," && wget --timeout=30 --tries=2 -O gcc-arm-none-eabi \"$ARMBINURL\" \\\n && sha256sum gcc-arm-none-eabi > /opt/build/arm-download.sha256")
out.write_text(s)
print("Original Dockerfile SHA256",hashlib.sha256(src.read_bytes()).hexdigest())
print("Derived Dockerfile SHA256",hashlib.sha256(out.read_bytes()).hexdigest())
