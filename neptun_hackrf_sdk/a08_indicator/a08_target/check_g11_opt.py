#!/usr/bin/env python3
"""G11-OPT U1. Run from a checkout with G11 history, C++17, Python 3.9+."""
from pathlib import Path
import argparse
import subprocess
import tempfile

TARGET = Path(__file__).resolve().parent
ROOT = TARGET.parents[2]
BASE = "6291e384e0d367fe3a4dfe6443c3ede5045185db"


def reference(name):
    spec = BASE + ":" + (TARGET / name).relative_to(ROOT).as_posix()
    return subprocess.check_output(["git", "show", spec], cwd=ROOT).decode()


def span(text, first, stop):
    start = text.index(first)
    return text[start:text.index(stop, start)]


def methods(text, name, renderer):
    code = span(text, "void Meter::present(",
                "}\n#endif\n#if defined(NEPTUN_RF_CAL_ROLE) || defined(NEPTUN_INDICATOR_VIEW_METHODS)")
    return ("namespace " + name + " {\nnamespace met=neptun_indicator::" + renderer + ";\n" +
            """
struct Meter {
    met::Frame desired_{},painted_{};
    bool paint_valid_{},dirty{};
    Rect area{0,0,240,30};
    Parent* root{};
    Rect screen_rect()const{return area;}
    mutable unsigned queries{};
    Parent* parent()const{++queries;return root;}
    void set_dirty(){dirty=true;}
    void present(const cr::Record&,uint16_t,MeterPeaks,uint8_t);
    void paint(Painter&);
};
""" + code + "\n}\n")


def run(tmp, sanitize):
    flags = ["-std=c++17", "-Wall", "-Wextra", "-Werror", "-I"+str(tmp), "-I"+str(TARGET)]
    flags += ["-O1", "-fsanitize=undefined", "-fno-sanitize-recover=all"] if sanitize else ["-O2"]
    (tmp/"reference.hpp").write_text(reference("meter_render.hpp"), encoding="utf-8")
    mock = reference("test_astra_g03_actual_native_paint.cpp")
    (tmp/"geometry.inc").write_text(span(mock, "using Coord=", "struct Painter{"))
    old = reference("native_view.cpp")
    for opt in (False, True):
        print("HOST", "A/B" if opt else "A/A", "UBSan" if sanitize else "O2", flush=True)
        other = (TARGET/"native_view.cpp").read_text(encoding="utf-8") if opt else old
        bodies = methods(old, "baseline", "g11_reference")
        bodies += methods(other, "candidate", "meter_render" if opt else "g11_reference")
        (tmp/"methods.inc").write_text(bodies, encoding="utf-8")
        exe = tmp/"replay.exe"
        subprocess.run(["g++", *flags, "-DEXPECT_OPT="+str(int(opt)),
                        str(TARGET/"test_g11_opt.cpp"), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ubsan", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="g11-opt-") as folder:
        run(Path(folder), args.ubsan)
