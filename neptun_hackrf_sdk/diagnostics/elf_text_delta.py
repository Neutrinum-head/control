#!/usr/bin/env python3
"""Read-only diagnostic for P04 rejection. Not a release gate."""
import datetime, hashlib, json, pathlib, sys
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "p04"))
from audit_veneer import ELF
from compare_main_elf import load, compare
from validate_m0 import REF_SHA, STAMPS

def require(ok, msg):
    if not ok:
        raise ValueError(msg)

def get(root):
    paths=list(pathlib.Path(root).rglob("application.elf"))
    require(len(paths)==1, f"{root}: expected exactly one application.elf, got {len(paths)}")
    p=paths[0]
    a=ELF(p)
    v,raw,_=a.sec(".text")
    buf=bytearray(raw)
    for addr,n,fmt in STAMPS:
        o=addr-v
        require(0<=o and o+n<len(buf) and buf[o+n]==0, "invalid build stamp")
        datetime.datetime.strptime(buf[o:o+n].decode("ascii"),fmt)
        buf[o:o+n]=bytes(n)
    return p, hashlib.sha256(p.read_bytes()).hexdigest(), v, bytes(buf), load("readelf",p)

def owners(layout, start, end):
    out=[]
    for name, entries in layout[1].items():
        for addr,size,typ,bind,vis,section in entries:
            if section!=".text" or typ not in ("FUNC","OBJECT") or not size:
                continue
            base=addr&~1 if typ=="FUNC" else addr
            if base<end and start<base+size:
                out.append(dict(name=name,start=hex(base),size=size,type=typ,bind=bind,visibility=vis))
    return sorted(out,key=lambda x:(x["start"],x["name"]))

def diff(a,b):
    p,sha,v,x,layout=a
    q,sha2,w,y,layout2=b
    meta=compare(layout,layout2)
    out=dict(reference=str(p),candidate=str(q),reference_sha256=sha,candidate_sha256=sha2,
             symbol_counts=meta["symbol_counts"], changed_symbols=meta["changed_symbols"],
             added_symbols=meta["added_symbols"],missing_symbols=meta["missing_symbols"],
             section_differences=meta["section_differences"])
    if v!=w or len(x)!=len(y):
        out.update(status="TEXT_LAYOUT_DIFFERENT",reference_base=hex(v),candidate_base=hex(w),
                   reference_size=len(x),candidate_size=len(y))
        return out
    offsets=[i for i,(aa,bb) in enumerate(zip(x,y)) if aa!=bb]
    ranges=[]
    for i in offsets:
        if ranges and ranges[-1][1]==i:
            ranges[-1][1]=i+1
        else:
            ranges.append([i,i+1])
    out.update(status="TEXT_IDENTICAL" if not offsets else "TEXT_DIFFERENT",
               normalized_different_bytes=len(offsets),
               ranges=[dict(start=hex(v+i),end_exclusive=hex(v+j),
                            reference=x[i:j].hex(),candidate=y[i:j].hex(),
                            reference_owners=owners(layout,v+i,v+j),
                            candidate_owners=owners(layout2,v+i,v+j)) for i,j in ranges])
    return out

def main():
    a,b,c=map(get,sys.argv[1:4])
    require(a[1]==REF_SHA,"wrong P01 ELF digest")
    report={"scope":"diagnostic only; not ABI certification; build stamps normalized exactly as P04",
            "P01_to_P06D":diff(a,b),"P01_to_P06DF1":diff(a,c),"P06D_to_P06DF1":diff(b,c)}
    out=pathlib.Path(sys.argv[4])
    out.parent.mkdir(parents=True,exist_ok=True)
    out.write_text(json.dumps(report,indent=2)+"\n")
    for name in ("P01_to_P06D","P01_to_P06DF1","P06D_to_P06DF1"):
        x=report[name]
        print(json.dumps({k:v for k,v in x.items() if k not in ("changed_symbols","added_symbols","missing_symbols","section_differences")},indent=2))
    require(report["P01_to_P06D"]["status"]=="TEXT_IDENTICAL","known-good P06D differs from P01; investigate provenance")
if __name__=="__main__":
    main()
