#!/usr/bin/env python3
"""Read-only inventory of built M4 ELF: linker RAM, heap boundaries, symbols."""
import hashlib,json,pathlib,re,subprocess
root=pathlib.Path("mayhem/build/firmware/baseband")
out=pathlib.Path("evidence")
def readelf(flag,p):
    return subprocess.check_output(["readelf",flag,str(p)],text=True)
def require(ok,msg):
    if not ok: raise ValueError(msg)
def main():
    files=sorted(root.rglob("baseband_*.elf"))
    require(len(files)>0,"no baseband ELF found")
    records=[]
    names=["__ram_start__","__ram_end__","__heap_base__","__heap_end__","__main_stack_base__","__main_stack_end__","__process_stack_base__","__process_stack_end__","_data","_edata","_bss_start","_bss_end"]
    for p in files:
        symbols=readelf("-sW",p)
        values={}
        for line in symbols.splitlines():
            fields=line.split()
            if len(fields)>=8 and fields[0].endswith(":") and fields[7] in names and fields[6]!="UND":
                k=fields[7];v=int(fields[1],16)
                require(k not in values or values[k]==v,f"{p}: ambiguous {k}")
                values[k]=v
        require(all(k in values for k in names[:8]),f"{p}: missing core linker symbols")
        require(values["__ram_start__"]==0x10000000 and values["__ram_end__"]==0x10020000,f"{p}: wrong M4 RAM map")
        require(values["__ram_start__"]<=values["__heap_base__"]<=values["__heap_end__"]==values["__ram_end__"],f"{p}: invalid heap range")
        require(values["__main_stack_end__"]-values["__main_stack_base__"]==1024 and values["__process_stack_end__"]-values["__process_stack_base__"]==4096,f"{p}: unexpected stacks")
        rec={"file":str(p),"sha256":hashlib.sha256(p.read_bytes()).hexdigest(),"symbols":values,
             "nominal_core_bytes":values["__heap_end__"]-values["__heap_base__"],
             "static_ram_bytes":values["__heap_base__"]-values["__ram_start__"]}
        records.append(rec)
        d=out/"m4"/p.stem;d.mkdir(parents=True,exist_ok=True)
        (d/"symbols.txt").write_text(symbols)
        (d/"sections.txt").write_text(readelf("-SW",p))
        (d/"program_headers.txt").write_text(readelf("-lW",p))
        if p.stem in ("baseband_spec_an","baseband_audio_beep","baseband_test"):
            (d/p.name).write_bytes(p.read_bytes())
        print(p.name,rec["nominal_core_bytes"],rec["static_ram_bytes"])
    (out/"P06E_M4_inventory.json").write_text(json.dumps(records,indent=2)+"\n")
    print("M4 inventory PASS:",len(records),"ELF; nominal capacity only, not runtime free heap")
if __name__=="__main__":main()
