#!/usr/bin/env python3
"""F6-only PRALINE link geometry. No firmware or loader source changes."""
from pathlib import Path
import hashlib,json,re,subprocess,sys,shlex
ROOT=Path("mayhem")
TARGET="neptun_ui_lab"
from adaptive_budget import VIRTUAL,PHYSICAL,RESERVE,CHECKSUM
PIN="834076356ef40c1cd5160a920ce6d912e83db427"
def require(ok,msg):
    if not ok: raise ValueError(msg)
def replace_once(s,a,b):
    require(s.count(a)==1,"unexpected pinned source: "+a)
    return s.replace(a,b)
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def patch_generator(s):
    require("STEP = 0x10000" in s and "LEN_K = 32" in s,"unexpected region geometry")
    s=replace_once(s,"len = {LEN_K}k\\n","len = {"+str(VIRTUAL//1024)+" if n == 'neptun_ui_lab' else LEN_K}k\\n")
    # Pinned generator contains the entire final section fragment on one line.
    # Pad the actual output section, not the concatenated M0/M4 file.
    s=replace_once(s,'        blocks.append(\n','        tail = "        . = ALIGN(4);\\n" if n == "neptun_ui_lab" else ""\n        blocks.append(\n')
    s=replace_once(s,r'f"        {pat}\n    }} > ram_external_app_{n}\n"',r'f"        {pat}\n{tail}    }} > ram_external_app_{n}\n"')
    return s
def verify_generation(stock,patched,generator):
    # Execute the exact pinned and transformed generator's generate() function
    # on isolated fixtures; no upstream files are written by this test.
    a={"__name__":"f6_generator_probe","__file__":str(generator.resolve())}
    b=a.copy()
    exec(compile(stock,str(generator),"exec"),a)
    exec(compile(patched,str(generator),"exec"),b)
    for env in (a,b):
        env["header_of"]=lambda tier:"MEMORY\n{\n"
    apps={"calculator":{"tier":0,"dir":"calculator"},TARGET:{"tier":0,"dir":TARGET},"spec_an":{"tier":2,"dir":"spec_an"}}
    count=0
    for tier in range(3):
        for order in (list(apps),list(reversed(apps))):
            for wildcard in (set(),set(apps)):
                x,n=a["generate"](tier,order,apps,wildcard)
                y,m=b["generate"](tier,order,apps,wildcard)
                expected,k=re.subn(r"(ram_external_app_neptun_ui_lab\s+\(rwx\) : org = 0x[0-9A-F]+, len = )32k",lambda m:m.group(1)+str(VIRTUAL//1024)+"k",x)
                require(k==1,"generator fixture target region")
                expected,k=re.subn(r"(\n)(    } > ram_external_app_neptun_ui_lab\n)",r"\g<1>        . = ALIGN(4);\n\g<2>",expected)
                require(k==1 and y==expected and n==m,"unexpected generator output delta")
                count+=1
    require(count==12,"generator fixture count")
    try:
        patch_generator(stock.replace("        blocks.append(\n","        blocks.append (\n"))
    except ValueError:
        pass
    else:
        raise ValueError("generator accepted altered source")
    print("F6_GENERATOR_SCOPE_EQUIVALENCE_PASS: 12 positive and 1 negative fixtures")
def prepare():
    require(subprocess.check_output(["git","-C",str(ROOT),"rev-parse","HEAD"],text=True).strip()==PIN,"wrong Mayhem pin")
    generator=ROOT/"tools/update_external_tier_ld.py"
    exporter=ROOT/"firmware/tools/export_external_apps.py"
    cm=ROOT/"firmware/baseband/CMakeLists.txt"
    loader=ROOT/"firmware/application/ui_external_items_menu_loader.cpp"
    mem=ROOT/"firmware/common/memory_map.hpp"
    before={str(p):sha(p) for p in (generator,exporter,cm,loader,mem)}
    for p in (generator,exporter,loader,mem):
        require(p.read_bytes()==subprocess.check_output(["git","-C",str(ROOT),"show","HEAD:"+str(p.relative_to(ROOT))]),"nonstock "+str(p))
    stock=generator.read_text()
    s=patch_generator(stock)
    verify_generation(stock,s,generator)
    generator.write_text(s)
    s=exporter.read_text()
    require("total <= m4_code_size" in s and "check_fits(external_image_prefix, app_image_len, len(m4_image), chunk_tag)" in s,"stock combined bound absent")
    s=replace_once(s,"section_end = section_address + maximum_application_size","section_end = section_address + ("+str(VIRTUAL)+" if os.path.basename(path) == 'external_app_neptun_ui_lab.himg' else maximum_application_size)")
    # Target-only export guard; the original physical check remains intact.
    anchor="\tcheck_fits(external_image_prefix, app_image_len, len(m4_image), chunk_tag)"
    guard=("\tif external_image_prefix == 'neptun_ui_lab':\n"
           "\t\tif chunk_tag != 'NME2' or m4_code_size != "+str(PHYSICAL)+" or app_image_len > "+str(VIRTUAL)+" or app_image_len + len(m4_image) + "+str(CHECKSUM)+" + "+str(RESERVE)+" > m4_code_size:\n"
           "\t\t\traise ValueError('NEPTUN-AMB-01 physical reserve or target layout rejected')\n")
    s=replace_once(s,anchor,guard+anchor)
    compile(s,str(exporter),"exec")
    exporter.write_text(s)
    s=cm.read_text()
    s=replace_once(s,"DeclareTargets(NME2 neptun_memory)","set(NEPTUN_F6_SAVED_MODE_FLAGS \"$"+"{MODE_FLAGS}\")\nset(MODE_FLAGS \"-Os -falign-functions=4\")\nDeclareTargets(NME2 neptun_memory)\nset(MODE_FLAGS \"$"+"{NEPTUN_F6_SAVED_MODE_FLAGS}\")")
    cm.write_text(s)
    after={str(p):sha(p) for p in (generator,exporter,cm,loader,mem)}
    require(before[str(loader)]==after[str(loader)] and before[str(mem)]==after[str(mem)],"loader/map changed")
    Path("evidence/F6_virtual_layout_source.json").write_text(json.dumps(dict(before=before,after=after,virtual=VIRTUAL,physical=PHYSICAL,reserve=RESERVE),indent=2)+"\n")
def verify():
    report=json.loads(Path("evidence/F6_virtual_layout_source.json").read_text())
    require((report["virtual"],report["physical"],report["reserve"])==(VIRTUAL,PHYSICAL,RESERVE),"wrong budget contract")
    for name,digest in report["after"].items():require(sha(Path(name))==digest,"changed scoped build input "+name)
    ld=ROOT/"build/firmware/application/external/external.ld"
    regions=re.findall(r"ram_external_app_(\w+)\s*\(rwx\)\s*:\s*org\s*=\s*(0x[0-9A-Fa-f]+)\s*,\s*len\s*=\s*(\d+)k",ld.read_text())
    require(regions and sum(n==TARGET for n,_,_ in regions)==1,"target region missing")
    ordered=sorted((int(a,16),int(k)*1024,n) for n,a,k in regions)
    for i,(a,k,n) in enumerate(ordered):
        require(k==(VIRTUAL if n==TARGET else 32768),"wrong link window "+n)
        if i+1<len(ordered):require(a+k<ordered[i+1][0],"overlapping virtual regions")
    # The extra end alignment must occur exactly once, inside F6's section.
    text=ld.read_text()
    blocks=re.findall(r"\.external_app_(\w+)\s*:[^{]*\{([^}]*)\}\s*>\s*ram_external_app_\w+",text,re.S)
    require(len(blocks)==len(regions),"unexpected external section geometry")
    require([n for n,body in blocks if ". = ALIGN(4);" in body]==[TARGET],"wrong F6 end alignment scope")
    rows=json.loads((ROOT/"build/compile_commands.json").read_text())
    r=[x for x in rows if x["file"].endswith("/firmware/baseband/proc_neptun_memory.cpp")]
    require(len(r)==1,"M4 compile command")
    flags=r[0].get("arguments") or shlex.split(r[0]["command"])
    opt=[f for f in flags if re.fullmatch(r"-O[0-3sgfast]+",f)]
    require(opt and opt[-1]=="-Os" and "-falign-functions=4" in flags,"wrong M4 size profile")
    print(json.dumps(dict(status="F6_SCOPED_VIRTUAL_LAYOUT_PASS",virtual=VIRTUAL,physical=PHYSICAL,reserve=RESERVE,m4_optimization=opt[-1]),indent=2))
if __name__=="__main__":
    require(len(sys.argv)==2 and sys.argv[1] in ("prepare","verify"),"prepare|verify")
    (prepare if sys.argv[1]=="prepare" else verify)()
