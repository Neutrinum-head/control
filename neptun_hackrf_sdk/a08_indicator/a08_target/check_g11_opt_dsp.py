#!/usr/bin/env python3
"""Compare every serialized field with the exact R1 source, no tolerance."""
import hashlib
from pathlib import Path
import subprocess
import tempfile
import sys

target = Path(__file__).resolve().parent
root = target.parents[2]
r1 = "0892041f9fa9a3e97cbbce562a8d49057aa9f289"
core = "8ef295ce422ba1d7eed1572024042e575396b7f6"


def blob(commit, path):
    return subprocess.check_output(["git", "show", commit+":"+path], cwd=root)


with tempfile.TemporaryDirectory(prefix="g11-m4-") as tmp:
    p = Path(tmp)
    for name in ("ipc_wire.hpp", "ipc_payload.hpp", "ipc_session.hpp", "ipc_shared.hpp"):
        (p/name).write_bytes(blob(core, "neptun_hackrf_sdk/core_02b/"+name))
    ref = p/"r1"
    ref.mkdir()
    for name in ("band_moments.hpp", "fir_decimate2.hpp"):
        (ref/name).write_bytes(blob(r1, (target/name).relative_to(root).as_posix()))
    flags = ["-std=c++17","-Wall","-Wextra","-Werror","-I"+str(p),"-I"+str(target),
             "-I"+str(root/"neptun_hackrf_sdk/p07a")]
    flags += ["-O1","-fsanitize=undefined,float-cast-overflow","-fno-sanitize-recover=all"] if "--ubsan" in sys.argv else ["-O2"]
    src = p/"probe.cpp"
    src.write_bytes((target/"test_g11_opt_dsp.cpp").read_bytes())
    (ref/"probe.cpp").write_bytes(src.read_bytes())
    results = []
    for path in (ref/"probe.cpp",src):
        exe = path.with_suffix(".exe")
        subprocess.run(["g++",*flags,"-DNEPTUN_G11_FIR_HOST=1",str(path),"-o",str(exe)],check=True)
        results.append(subprocess.check_output([str(exe)]))
    assert results[0] == results[1] and len(results[0].splitlines()) == 2368
    print("G11_M4_EXACT_R1_PASS", hashlib.sha256(results[0]).hexdigest())
