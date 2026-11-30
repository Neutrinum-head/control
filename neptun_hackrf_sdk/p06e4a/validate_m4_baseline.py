#!/usr/bin/env python3
"""E4A read-only baseline validation. Not a candidate release gate."""
import argparse
import hashlib
import json
import pathlib
import re
import struct

RAM0,RAM1=0x10000000,0x10020000
CODE=0x10080000
LIMIT=65536
SELECTED=("baseband_audio_beep","baseband_test","baseband_spec_an")
NAMES=("__ram_start__","__ram_end__","__heap_base__","__heap_end__",
       "__main_stack_base__","__main_stack_end__","__process_stack_base__","__process_stack_end__")
def require(ok,msg):
    if not ok:
        raise ValueError(msg)
def sha(b):
    return hashlib.sha256(b).hexdigest()
def span(a,n,lo,hi):
    return lo<=a and 0<=n and a+n<=hi
def layout(s):
    require(all(k in s for k in NAMES),"missing linker symbols")
    require(s[NAMES[0]]==RAM0 and s[NAMES[1]]==RAM1,"RAM bounds")
    mb,me,pb,pe=[s[k] for k in NAMES[4:]]
    hb,he=s[NAMES[2]],s[NAMES[3]]
    require(mb==RAM0 and me-mb==1024 and pb==me and pe-pb==4096,"stack layout")
    require(pe<=hb<=he==RAM1 and all(x%4==0 for x in (mb,me,pb,pe,hb,he)),"heap bounds")
    return he-hb,hb-RAM0
def read_symbols(txt):
    out={}
    for l in txt.splitlines():
        f=l.split()
        if len(f)>=8 and f[0].endswith(":") and f[6]!="UND" and f[7] in NAMES:
            k,v=f[7],int(f[1],16)
            require(k not in out or out[k]==v,"ambiguous symbol")
            out[k]=v
    return out
def report_phdr(txt):
    records=[]
    for l in txt.splitlines():
        f=l.split()
        if f and f[0]=="LOAD":
            require(len(f)>=7,"malformed LOAD")
            records.append(tuple(int(x,16) for x in f[1:6]))
    require(records,"no LOAD segments")
    return records
def segments(rows):
    for off,v,p,fs,ms in rows:
        require(fs<=ms,"filesz exceeds memsz")
        if ms:
            require(span(v,ms,0,LIMIT) or span(v,ms,RAM0,RAM1),"LOAD VMA outside allowed regions")
        if fs:
            require(span(p,fs,0,LIMIT),"LOAD LMA outside code")
def unpack(fmt,b,o):
    require(0<=o<=len(b)-struct.calcsize(fmt),"truncated ELF")
    return struct.unpack_from(fmt,b,o)
def inspect_elf(b):
    require(len(b)>=52 and b[:7]==b"\x7fELF\x01\x01\x01","not ELF32 LE")
    _,typ,mach,ver,entry,phoff,shoff,flags,ehsize,phsize,phnum,shsize,shnum,shstr=unpack("<16sHHIIIIIHHHHHH",b,0)
    require(typ==2 and mach==40 and ver==1 and flags>>24==5,"not ARM EABI5 executable")
    require(ehsize==52 and phsize==32 and shsize==40 and phnum>0 and shnum>0,"invalid ELF tables")
    require(phoff+phnum*phsize<=len(b) and shoff+shnum*shsize<=len(b),"truncated tables")
    ph=[unpack("<8I",b,phoff+i*phsize) for i in range(phnum)]
    loads=[(o,v,p,fs,ms) for t,o,v,p,fs,ms,f,a in ph if t==1]
    require(loads,"no LOAD segments")
    segments(loads)
    for o,v,p,fs,ms in loads:
        require(o+fs<=len(b),"truncated segment")
    require(entry&1 and any(t==1 and f&1 and span(entry&~1,2,v,v+fs) for t,o,v,p,fs,ms,f,a in ph),"invalid Thumb entry")
    # Reconstruct objcopy-style image from allocated, file-backed sections using LMA.
    chunks=[]
    for i in range(1,shnum):
        name,t,f,v,o,n,link,info,align,entsize=unpack("<10I",b,shoff+i*shsize)
        if not f&2 or not n:
            continue
        require(span(v,n,0,LIMIT) or span(v,n,RAM0,RAM1),"allocated section VMA")
        if t==8:
            continue
        require(o+n<=len(b),"truncated section")
        lm=[p+v-sv for so,sv,p,fs,ms in loads if span(v,n,sv,sv+fs) and o-so==v-sv]
        require(len(set(lm))==1,"ambiguous section LMA")
        a=lm[0]
        require(span(a,n,0,LIMIT),"section LMA outside code")
        chunks.append((a,b[o:o+n]))
    chunks.sort()
    require(chunks and chunks[0][0]==0,"missing vector image")
    image=bytearray()
    for a,data in chunks:
        require(a>=len(image),"overlapping file-backed sections")
        image.extend(bytes(a-len(image)))
        image.extend(data)
    require(len(image)>=8 and len(image)%4==0,"unaligned image")
    sp,reset=unpack("<II",image,0)
    require(sp==RAM0+1024,"invalid initial MSP")
    require(reset&1 and (reset&~1)==(entry&~1),"invalid reset vector")
    return bytes(image),loads
def sum32(b):
    require(len(b)%4==0,"word alignment")
    return sum(x[0] for x in struct.iter_unpack("<I",b))&0xffffffff
def package(b,image,tag):
    require(88<=len(b)<=LIMIT and sum32(b)==0,"PPMA size/checksum")
    base,entry,header,version=unpack("<4I",b,0)
    off=unpack("<I",b,80)[0]
    require(header==3 and version==0x1021a7a0,"PPMA version")
    require(len(tag)==4 and tag!=bytes(4) and b[76:80]==tag,"M4 tag")
    require(84<=off<=32768 and off%4==0 and off<len(b)-4,"M4 offset")
    require(b[off:-4]==image,"M4 payload differs from ELF")
    require(base==CODE+len(image),"M0 base")
    require(entry&1 and span(entry&~1,2,base,base+off),"M0 entry")
    # Loader copies checksum with M4: full footprint includes final four bytes.
    require(off+len(image)+4<=LIMIT,"combined footprint")
def validate(root,reference):
    inv=list(root.rglob("P06E_M4_inventory.json"))
    require(len(inv)==1,"missing/ambiguous inventory")
    inv=inv[0]
    records=json.loads(inv.read_text())
    require(len(records)==64,"inventory count")
    names=set()
    rows=[]
    images={}
    for rec in records:
        name=pathlib.Path(rec["file"]).stem
        require(re.fullmatch(r"baseband_[a-z0-9_]+",name) and name not in names,"invalid/duplicate name")
        names.add(name)
        d=inv.parent/"m4"/name
        sym=read_symbols((d/"symbols.txt").read_text())
        require(sym=={k:rec["symbols"][k] for k in NAMES},"inventory symbol mismatch")
        core,static=layout(sym)
        require(core==rec["nominal_core_bytes"] and static==rec["static_ram_bytes"],"inventory size mismatch")
        ph=report_phdr((d/"program_headers.txt").read_text())
        segments(ph)
        require((d/"sections.txt").stat().st_size>0,"empty sections report")
        if name in SELECTED:
            b=(d/(name+".elf")).read_bytes()
            require(sha(b)==rec["sha256"],"ELF hash mismatch")
            image,actual=inspect_elf(b)
            require(actual==ph,"ELF vs program header report mismatch")
            images[name]=image
        rows.append({"name":name,"nominal_core_bytes":core,"static_ram_bytes":static})
    require(set(images)==set(SELECTED),"missing selected ELF")
    pp=list(reference.rglob("spec_an.ppma"))
    require(len(pp)==1,"missing/ambiguous P01 PPMA")
    b=pp[0].read_bytes()
    require(sha(b)=="53cb3b55c7867141ab3d33f18b87024848777113bb6b4c30ea414d93f8a913e0","P01 PPMA digest")
    package(b,images["baseband_spec_an"],b"PSAN")
    return {"status":"E4A_BASELINE_PASS","report_layouts":len(rows),"raw_elfs":len(images),"reference_ppma":1,
            "images":{k:{"bytes":len(v),"sha256":sha(v)} for k,v in images.items()},
            "layouts":rows,"scope":"baseline only; no candidate M0 imports or IPC ABI or runtime qualification"}
def main():
    p=argparse.ArgumentParser()
    p.add_argument("evidence",type=pathlib.Path)
    p.add_argument("reference",type=pathlib.Path)
    p.add_argument("report",type=pathlib.Path)
    a=p.parse_args()
    try:
        result=validate(a.evidence,a.reference)
    except (OSError,ValueError,KeyError,TypeError,struct.error) as e:
        result={"status":"REJECTED","reason":str(e)}
    a.report.parent.mkdir(parents=True,exist_ok=True)
    a.report.write_text(json.dumps(result,indent=2)+"\n")
    print(json.dumps({k:v for k,v in result.items() if k!="layouts"},indent=2))
    return int(result["status"]!="E4A_BASELINE_PASS")
if __name__=="__main__":
    raise SystemExit(main())
