#!/usr/bin/env python3
"""NEPTUN-AMB-01 / F6-only PRALINE budget. Virtual != physical."""
import hashlib,json,os,pathlib,re,sys
# CI73 MAP: M0=42172; actual M4 ELF load extent=20188.
# Rebalance only the synthetic window, still strictly below its 64 KiB stride.
# At 42 KiB and that M4 size the combined reserve is 2336 B (minimum 2048).
PHYSICAL=64*1024
CHECKSUM=4
CODE=0x10080000
LEGACY=(42*1024,2*1024)
F179F=(43*1024,1400)
F179G=(43*1024,1500)
F179G_ABOUT=(43*1024,1400)
F179F_BRANCH="work/neptun-spectrum-f179f-qualification"
F179G_BRANCH="work/neptun-spectrum-f179g-qualification"
F179G_ABOUT_BRANCH="work/neptun-spectrum-f179g-about-qualification"
LEGACY_BRANCHES={"","work/neptun-spectrum"}|{"work/neptun-spectrum-"+v+"-qualification" for v in ("f178","f178b","f178c","f178d","f179","f179a","f179b","f179c","f179d","f179e")}
def require(ok,msg):
    if not ok: raise ValueError(msg)
def policy(branch):
    if branch==F179F_BRANCH:return F179F
    if branch==F179G_BRANCH:return F179G
    if branch==F179G_ABOUT_BRANCH:return F179G_ABOUT
    require(branch in LEGACY_BRANCHES,"unknown qualification branch")
    return LEGACY
ACTIVE_BRANCH=os.environ.get("GITHUB_HEAD_REF","")
VIRTUAL,RESERVE=policy(ACTIVE_BRANCH)
def evaluate(m0,m4,branch=None):
    VIRTUAL,RESERVE=policy(ACTIVE_BRANCH if branch is None else branch)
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
    VIRTUAL,RESERVE=policy("")
    positive=[(41300,21780,2452),(41704,21780,2048),
              (VIRTUAL,PHYSICAL-VIRTUAL-CHECKSUM-RESERVE,RESERVE),
              (84,8,PHYSICAL-84-8-CHECKSUM),
              (42172,20188,3172),(VIRTUAL,20188,2336)]
    for m0,m4,free in positive:
        r=evaluate(m0,m4,"")
        require(r["combined_reserve"]==free and m0<=r["allowed_m0"],"positive fixture")
    negative=[(41708,21780,"adaptive reserve"),(VIRTUAL+4,8,"virtual M0 window"),
              (VIRTUAL,PHYSICAL,"physical combined overflow"),(41301,21780,"image alignment"),
              (VIRTUAL+4,20188,"virtual M0 window"),(VIRTUAL,20480,"adaptive reserve"),
              (41300,21781,"image alignment"),(80,21780,"invalid image lengths"),
              (41300,0,"invalid image lengths"),(41300,-4,"invalid image lengths")]
    for m0,m4,why in negative:
        try: evaluate(m0,m4,"")
        except ValueError as exc: require(str(exc)==why,"wrong rejection: "+str(exc))
        else: raise ValueError("accepted invalid budget")
    print("NEPTUN-AMB-01 BUDGET PASS: 6 positive / 10 negative")
    # F17.9f owner-approved branch only (28.12.2026): 43 KiB virtual,
    # >=1400 B combined reserve. Existing policy fixtures above still run.
    assert all(policy(b)==LEGACY for b in LEGACY_BRANCHES)
    assert policy(F179F_BRANCH)==F179F
    positives=[(43832,20220,1480),(43912,20220,1400),(44032,20096,1404)]
    for m0,m4,free in positives:
        r=evaluate(m0,m4,F179F_BRANCH)
        require(r["combined_reserve"]==free and r["virtual_m0_limit"]==44032
                and r["minimum_combined_reserve"]==1400 and r["physical_combined_limit"]==65536
                and m0<=r["allowed_m0"],"F179f positive fixture")
    negative_f=[(43916,20220,"adaptive reserve"),(44036,8,"virtual M0 window"),
                (44032,65536,"physical combined overflow"),(43834,20220,"image alignment"),
                (43832,20222,"image alignment"),(80,20220,"invalid image lengths")]
    for m0,m4,why in negative_f:
        try:evaluate(m0,m4,F179F_BRANCH)
        except ValueError as exc:require(str(exc)==why,"F179f wrong rejection: "+str(exc))
        else:raise ValueError("F179f accepted invalid budget")
    for branch in ("work/neptun-spectrum-f179h-qualification","work/neptun-spectrum-f179f-qualification-other","unknown"):
        try:policy(branch)
        except ValueError as exc:require(str(exc)=="unknown qualification branch","unexpected branch rejection")
        else:raise ValueError("unknown branch acquired budget")
    # Same bytes may be rejected by history and accepted by explicit F17.9f.
    try:evaluate(43912,20220,"work/neptun-spectrum-f179e-qualification")
    except ValueError as exc:require(str(exc)=="virtual M0 window","historical branch policy changed")
    else:raise ValueError("historical branch acquired F179f window")
    print("F17.9f explicit budget PASS: 3 positive / 10 negative incl unknown and historical branch")
    # Owner approved F17.9g-only 43 KiB synthetic and >=1500 B reserve.
    # The exact historical F script (including then-unknown G) runs on its
    # own pinned tree as an independent CI fixture; F remains unchanged.
    assert policy(F179F_BRANCH)==F179F and policy(F179G_BRANCH)==F179G
    for m0,m4,free in [(43736,20220,1576),(43812,20220,1500),(44032,19996,1504)]:
        r=evaluate(m0,m4,F179G_BRANCH)
        require(r["combined_reserve"]==free and r["virtual_m0_limit"]==44032
                and r["minimum_combined_reserve"]==1500 and r["physical_combined_limit"]==65536
                and m0<=r["allowed_m0"],"F179g positive fixture")
    for m0,m4,why in [(43816,20220,"adaptive reserve"),(44036,8,"virtual M0 window"),
        (44032,65536,"physical combined overflow"),(43734,20220,"image alignment"),
        (43736,20222,"image alignment"),(80,20220,"invalid image lengths"),
        (43912,20220,"adaptive reserve")]:
        try:evaluate(m0,m4,F179G_BRANCH)
        except ValueError as exc:require(str(exc)==why,"F179g wrong rejection: "+str(exc))
        else:raise ValueError("F179g accepted invalid budget")
    try:policy("work/neptun-spectrum-f179g-qualification-other")
    except ValueError as exc:require(str(exc)=="unknown qualification branch","unexpected branch rejection")
    else:raise ValueError("unknown branch acquired G budget")
    require(evaluate(43912,20220,F179F_BRANCH)["combined_reserve"]==1400,"F policy changed")
    print("F17.9g explicit budget PASS: 3 positive / 8 negative; F policy unchanged")

    # Owner's ABOUT-only approval Sentinel_631bc058478481919f9c99fb5a2fe718.
    assert policy(F179G_BRANCH)==F179G and policy(F179F_BRANCH)==F179F
    for m0,free in [(43856,1456),(43912,1400)]:
        r=evaluate(m0,20220,F179G_ABOUT_BRANCH)
        require(r["combined_reserve"]==free and r["allowed_m0"]==43912
                and r["virtual_m0_limit"]==44032 and r["physical_combined_limit"]==65536
                and r["minimum_combined_reserve"]==1400,"ABOUT positive fixture")
    for m0,m4,branch,why in [(43916,20220,F179G_ABOUT_BRANCH,"adaptive reserve"),
        (44036,8,F179G_ABOUT_BRANCH,"virtual M0 window"),
        (44032,65536,F179G_ABOUT_BRANCH,"physical combined overflow"),
        (43856,20220,F179G_BRANCH,"adaptive reserve"),
        (43855,20220,F179G_ABOUT_BRANCH,"image alignment"),
        (43856,20220,F179G_ABOUT_BRANCH+"-other","unknown qualification branch")]:
        try:evaluate(m0,m4,branch)
        except ValueError as exc:require(str(exc)==why,"ABOUT wrong rejection: "+str(exc))
        else:raise ValueError("ABOUT accepted invalid budget")
    print("F17.9g-ABOUT scoped budget PASS: 2 positive / 6 negative")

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
