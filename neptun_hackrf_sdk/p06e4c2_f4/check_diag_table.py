#!/usr/bin/env python3
"""Supplement unchanged F3 placement gate; require the second explicit table."""
import pathlib,sys,json
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"p06e4c2_f3"))
import section_audit as s
p=pathlib.Path(sys.argv[1])
a=s.inspect(p)
t=a["inside"].get(".rodata.ui.external_app.neptun_ui_lab.diag_text")
s.require(t is not None and t["size"]==576 and t["type"]==1 and not t["flags"]&1,"diagnostic table misplaced")
print(json.dumps({"status":"F4_DIAGNOSTIC_TABLE_PASS","object_sha256":a["sha256"],"table":t},indent=2))
