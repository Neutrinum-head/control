#!/usr/bin/env python3
"""Read-only early footprint report, not a prediction of final linker size."""
import hashlib
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "p06e4c2_f3"))
from section_audit import inspect

LIMIT = 32768
RESERVE_GOAL = 2048

def report(obj, linked_map=None):
    r = inspect(pathlib.Path(obj))
    sections = r["inside"]
    raw = sum(x["size"] for x in sections.values())
    align_bound = sum(max(0, x["align"] - 1) for x in sections.values())
    out = {
        "status": "RAW_TARGET_BUDGET_WARNING" if raw > LIMIT-RESERVE_GOAL else "RAW_TARGET_BUDGET_REVIEW",
        "object_sha256": r["sha256"],
        "region_limit": LIMIT,
        "raw_target_section_bytes": raw,
        "nominal_raw_reserve": LIMIT-raw,
        "section_alignment_padding_upper_bound": align_bound,
        "largest_sections": sorted(
            ({"name": n, "bytes": x["size"]} for n, x in sections.items()),
            key=lambda x: -x["bytes"])[:15],
        "scope": "Heuristic only. Actual link includes GC, merging, alignment, veneers and other input sections. Raw bytes are not final size.",
    }
    if linked_map is not None:
        p = pathlib.Path(linked_map)
        s = p.read_text()
        matches = re.findall(r"^\.external_app_neptun_ui_lab\s*\n\s+0x[0-9a-fA-F]+\s+(0x[0-9a-fA-F]+)", s, re.M)
        if len(matches) != 1:
            raise ValueError("missing or ambiguous linked target section")
        actual = int(matches[0], 16)
        out.update(linked_target_bytes=actual, linked_reserve=LIMIT-actual,
                   linked_minus_raw=actual-raw,
                   linked_region_status="FIT" if actual <= LIMIT else "OVERFLOW",
                   map_sha256=hashlib.sha256(p.read_bytes()).hexdigest())
    return out

if __name__ == "__main__":
    if len(sys.argv) not in (3, 4):
        raise SystemExit("usage: prelink_budget.py object.o report.json [application.map]")
    r = report(sys.argv[1], sys.argv[3] if len(sys.argv)==4 else None)
    pathlib.Path(sys.argv[2]).write_text(json.dumps(r, indent=2)+"\n")
    print(json.dumps(r, indent=2))
