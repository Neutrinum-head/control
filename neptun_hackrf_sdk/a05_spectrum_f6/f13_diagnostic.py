#!/usr/bin/env python3
"""Lane-local diagnostic using the actual link window, not a physical reserve gate."""
import json,pathlib,sys
from adaptive_budget import VIRTUAL,PHYSICAL,RESERVE
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"a04_f7_diag"))
import prelink_budget as previous
previous.LIMIT=VIRTUAL
previous.RESERVE_GOAL=0
if __name__=="__main__":
    if len(sys.argv) not in (3,4):raise SystemExit("object.o report.json [application.map]")
    r=previous.report(sys.argv[1],sys.argv[3] if len(sys.argv)==4 else None)
    r.update(physical_combined_limit=PHYSICAL,minimum_combined_reserve=RESERVE,
             physical_status="DEFERRED_TO_MANDATORY_ADAPTIVE_GATE",
             scope="Raw object heuristic / linked M0 window only; combined reserve verified independently with actual M4 image.")
    pathlib.Path(sys.argv[2]).write_text(json.dumps(r,indent=2)+"\n")
    print(json.dumps(r,indent=2))
