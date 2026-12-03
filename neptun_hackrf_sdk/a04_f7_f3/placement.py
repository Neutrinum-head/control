#!/usr/bin/env python3
"""Same archived controls and outside-section comparison; production has no P06 tables."""
import json,pathlib,sys
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"p06e4c2_f3"))
import section_audit as s
a,b,c,out=map(pathlib.Path,sys.argv[1:])
r,n,p=s.inspect(a),s.inspect(b),s.inspect(c)
s.require(r["sha256"]==s.F1_SHA and n["sha256"]==s.F2_SHA,"wrong archived object digest")
s.require(len(r["outside"])==14,"wrong F1 baseline")
s.require(s.diff(r["outside"],n["outside"])=={k:"new" for k in s.LEAKS},"negative control mismatch")
d=s.diff(r["outside"],p["outside"])
legacy=[k for k in p["inside"] if k.endswith((".fsm_text",".diag_text"))]
report={"status":"PREBUILD_PLACEMENT_PASS" if not d and not legacy else "REJECTED",
        "candidate_sha256":p["sha256"],"candidate_rejected":d,"legacy_sections":legacy,
        "scope":"same archived controls and allocated outside-section comparison; obsolete P06 tables absent"}
out.write_text(json.dumps(report,indent=2)+"\n");print(json.dumps(report,indent=2))
s.require(report["status"]=="PREBUILD_PLACEMENT_PASS","candidate placement rejected")
