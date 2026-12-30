#!/usr/bin/env python3
"""Compare every serialized field with R1, D1, D3, D4, D5, D6, D7, D8, D9 and D10, no tolerance."""
import hashlib
from pathlib import Path
import subprocess
import tempfile
import sys

target = Path(__file__).resolve().parent
root = target.parents[2]
r1 = "0892041f9fa9a3e97cbbce562a8d49057aa9f289"
d1 = "70ce36d0b622858ef135c3448ef41de621cdaff0"
d3 = "b4e4a8079d3b6c13b0b88d5f611b5c1f0ccbb36a"
d4 = "6008aeb70709825ec5a8d642ea677248dfc6a2c0"
d5 = "1066c50d6cf12c4118ce10e5fdc0f7fa08329eb7"
d6 = "81edb0570f273612ac196a87ac28337babe0e55f"
d7 = "dc2c4348b8f12e31cc40aea1a4d807d4178ee4c7"
d8 = "4a1469ff8cf2fc060679918b2bcf8abdf18f363a"
d9 = "78d991f2e9d4035a3886251976011bb2fbaaf0a3"
d10 = "e2231effe089e37af420610b64dcf3c3f6081271"
core = "8ef295ce422ba1d7eed1572024042e575396b7f6"


def blob(commit, path):
    return subprocess.check_output(["git", "show", commit+":"+path], cwd=root)


with tempfile.TemporaryDirectory(prefix="g11-m4-") as tmp:
    p = Path(tmp)
    for name in ("ipc_wire.hpp", "ipc_payload.hpp", "ipc_session.hpp", "ipc_shared.hpp"):
        (p/name).write_bytes(blob(core, "neptun_hackrf_sdk/core_02b/"+name))
    refs = []
    for revision in (r1,d1,d3,d4,d5,d6,d7,d8,d9,d10):
        ref = p/revision[:8]
        ref.mkdir()
        for name in ("band_moments.hpp", "fir_decimate2.hpp"):
            (ref/name).write_bytes(blob(revision, (target/name).relative_to(root).as_posix()))
        refs.append(ref/"probe.cpp")
    flags = ["-std=c++17","-Wall","-Wextra","-Werror","-I"+str(p),"-I"+str(target),
             "-I"+str(root/"neptun_hackrf_sdk/p07a")]
    flags += ["-O1","-fsanitize=undefined,float-cast-overflow","-fno-sanitize-recover=all"] if "--ubsan" in sys.argv else ["-O2"]
    src = p/"probe.cpp"
    src.write_bytes((target/"test_g11_opt_dsp.cpp").read_bytes())
    # Compile the production source admission and retirement body verbatim.
    native = (target/"native_processor.cpp").read_text()
    start = native.index("struct IQSource {")
    (p/"iq_source.inc").write_text(native[start:native.index("} cache_;",start)+9])
    start = native.index("const bool share=kind==3")
    body = native[start:native.index("\n#endif",start)]
    assert body.count("cache_.group.fresh(")==2 and "cache_.moments=b;" in body
    (p/"acquire.inc").write_text(body)
    root_src = (target/"native_root.cpp").read_text()
    start = root_src.index("if(st.audio||",root_src.index("if(translated){"))
    (p/"tile_gate.inc").write_text(root_src[start:root_src.index("{",start)]+"return false;")
    start = native.index("const bool geometry=!source")
    (p/"tile_geometry.inc").write_text(native[start:native.index(";",start)+1])
    for text,guard,step in ((native,"if(!source||last_diag_.rate)","selected->cursor=bp::advance"),
                            (root_src,"if(!requested_source_||state.diag.rate)","state.cursor=bp::advance")):
        assert "".join(text.split()).replace("#endif","").count(guard+step)==1
    results = []
    for path in (*refs,src):
        if path != src:
            path.write_bytes(src.read_bytes())
        exe = path.with_suffix(".exe")
        extra = ["-DNEPTUN_D18_PROBE=1"] if path == src else []
        subprocess.run(["g++",*flags,*extra,"-DNEPTUN_G11_FIR_HOST=1","-DNEPTUN_G11_IQ_HOST=1","-DNEPTUN_G11_D3_HOST=1","-DNEPTUN_G11_D5_HOST=1","-DNEPTUN_G11_D6_HOST=1",str(path),"-o",str(exe)],check=True)
        results.append(subprocess.check_output([str(exe)]))
    assert results[0] == results[1] == results[2] == results[3] == results[4] == results[5] == results[6] == results[7] == results[8] == results[9] == results[10] and len(results[0].splitlines()) == 2368
    print("G11_M4_EXACT_R1_D1_D3_D4_D5_D6_D7_D8_D9_D10_PASS", hashlib.sha256(results[0]).hexdigest())
