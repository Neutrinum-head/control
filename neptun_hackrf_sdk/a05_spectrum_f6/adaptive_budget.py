#!/usr/bin/env python3
"""NEPTUN-AMB-01 / F6-only PRALINE budget. Virtual != physical."""
import hashlib,json,pathlib,re,sys
# CI73 MAP: M0=42172; actual M4 ELF load extent=20188.
# Rebalance only the synthetic window, still strictly below its 64 KiB stride.
# At 42 KiB and that M4 size the combined reserve is 2336 B (minimum 2048).
VIRTUAL=42*1024
PHYSICAL=64*1024
RESERVE=2*1024
CHECKSUM=4
CODE=0x10080000
def require(ok,msg):
    if not ok: raise ValueError(msg)
def evaluate(m0,m4):
    require(type(m0) is int and type(m4) is int and m0>=84 and m4>=8,"invalid image lengths")
    require(m0%4==0 and m4%4==0,"image alignment")
    require(m0<=VIRTUAL,"virtual M0 window")
    total=m0+m4+CHECKSUM
    require(total<=PHYSICAL,"physical combined overflow")
    free=PHYSICAL-total
    require(free>=RESERVE,"adaptive reserve")
    return dict(virtual_m0_limit=VIRTUAL,physical_combined_limit=PHYSICAL,
                minimum_combined_reserve=RESERVE,checksum_bytes=CHECKSUM,
                m0_bytes=m0,m4_bytes=m4,ppma_bytes=total,combined_reserve=free,
                allowed_m0=min(VIRTUAL,(PHYSICAL-m4-CHECKSUM-RESERVE)//4*4),
                m0_base=hex(CODE+m4),m0_end_exclusive=hex(CODE+m4+m0))
def test():
    positive=[(41300,21780,2452),(41704,21780,2048),
              (VIRTUAL,PHYSICAL-VIRTUAL-CHECKSUM-RESERVE,RESERVE),
              (84,8,PHYSICAL-84-8-CHECKSUM),
              (42172,20188,3172),(VIRTUAL,20188,2336)]
    for m0,m4,free in positive:
        r=evaluate(m0,m4)
        require(r["combined_reserve"]==free and m0<=r["allowed_m0"],"positive fixture")
    negative=[(41708,21780,"adaptive reserve"),(VIRTUAL+4,8,"virtual M0 window"),
              (VIRTUAL,PHYSICAL,"physical combined overflow"),(41301,21780,"image alignment"),
              (VIRTUAL+4,20188,"virtual M0 window"),(VIRTUAL,20480,"adaptive reserve"),
              (41300,21781,"image alignment"),(80,21780,"invalid image lengths"),
              (41300,0,"invalid image lengths"),(41300,-4,"invalid image lengths")]
    for m0,m4,why in negative:
        try: evaluate(m0,m4)
        except ValueError as exc: require(str(exc)==why,"wrong rejection: "+str(exc))
        else: raise ValueError("accepted invalid budget")
    print("NEPTUN-AMB-01 BUDGET PASS: 6 positive / 10 negative")
def linked(map_path,image_path,report_path):
    p=pathlib.Path(map_path);q=pathlib.Path(image_path)
    matches=re.findall(r"^\.external_app_neptun_ui_lab\s*\n\s+(0x[0-9a-fA-F]+)\s+(0x[0-9a-fA-F]+)",p.read_text(),re.M)
    require(len(matches)==1,"missing/ambiguous linked M0")
    address,size=map(lambda x:int(x,16),matches[0])
    r=evaluate(size,q.stat().st_size)
    r.update(status="AMB_LINKED_BUDGET_PASS",virtual_m0_address=hex(address),
             map_sha256=hashlib.sha256(p.read_bytes()).hexdigest(),m4_sha256=hashlib.sha256(q.read_bytes()).hexdigest())
    pathlib.Path(report_path).write_text(json.dumps(r,indent=2)+"\n")
    print(json.dumps(r,indent=2))
if __name__=="__main__":
    if sys.argv[1:]==["test"]:test()
    elif len(sys.argv)==5 and sys.argv[1]=="linked":linked(*sys.argv[2:])
    else:raise SystemExit("test | linked MAP M4.bin REPORT")
