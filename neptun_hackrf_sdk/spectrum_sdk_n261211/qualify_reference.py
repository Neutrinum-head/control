#!/usr/bin/env python3
"""Clean target reference qualification. No PPMA release or SDK alteration."""
import hashlib,json,pathlib,struct,subprocess,sys,urllib.request,zipfile
root=pathlib.Path("mayhem")
out=pathlib.Path("reference-evidence")
target=json.loads(pathlib.Path("neptun_hackrf_sdk/spectrum_sdk_n261211/target.json").read_text())
t=target["target"]
def require(ok,msg):
    if not ok: raise ValueError(msg)
def sha(p):
    h=hashlib.sha256()
    with p.open("rb") as f:
        for data in iter(lambda:f.read(1024*1024),b""):h.update(data)
    return h.hexdigest()
def git(*args):return subprocess.check_output(["git","-C",str(root),*args],text=True).strip()
def source():
    require(git("rev-parse","HEAD")==t["mayhem"],"wrong Mayhem pin")
    require(git("rev-parse","HEAD:hackrf")==t["hackrf"],"wrong HackRF gitlink")
    require(git("status","--porcelain","--untracked-files=no")=="","dirty tracked source")
    sub=git("submodule","status","--recursive")
    require(sub and all(x.startswith(" ") for x in subprocess.check_output(["git","-C",str(root),"submodule","status","--recursive"],text=True).splitlines()),"submodule status")
    require(subprocess.check_output(["git","-C",str(root/"hackrf"),"rev-parse","HEAD"],text=True).strip()==t["hackrf"],"wrong HackRF checkout")
    out.mkdir(exist_ok=True)
    (out/"submodules.txt").write_text(sub+"\n")
def archive(k):
    a=target["official"][k]
    p=out/a["name"]
    url="https://github.com/portapack-mayhem/mayhem-firmware/releases/download/"+target["official"]["tag"]+"/"+a["name"]
    req=urllib.request.Request(url,headers={"User-Agent":"NEPTUN-SPECTRUM-SDK-REFERENCE"})
    with urllib.request.urlopen(req,timeout=180) as response,p.open("wb") as f:
        for block in iter(lambda:response.read(1024*1024),b""):f.write(block)
    require(sha(p)==a["sha256"],"official archive SHA256 mismatch "+k)
    return p
def member(z,name):
    matches=[n for n in z.namelist() if pathlib.PurePosixPath(n).name==name]
    require(len(matches)==1,"missing/ambiguous official member "+name)
    return z.read(matches[0])
def main():
    source()
    f=root/"build/firmware"
    files=[f/"application/application.elf",f/"application/application.map",f/"portapack-mayhem-firmware.bin"]
    require(all(p.is_file() and p.stat().st_size for p in files),"reference outputs missing")
    r={"target":t,"toolchain":target["toolchain"],"files":{str(p):sha(p) for p in files},"stock_ppma":{}}
    fw=archive("firmware")
    with zipfile.ZipFile(fw) as z:
        official=member(z,"firmware_hpro.bin")
        local=files[2].read_bytes()
        r["firmware"]={"official_sha256":hashlib.sha256(official).hexdigest(),"local_sha256":hashlib.sha256(local).hexdigest(),"match":official==local}
    fw.unlink()
    require(r["firmware"]["match"],"official firmware mismatch")
    sd=archive("sd")
    with zipfile.ZipFile(sd) as z:
        for name in ("font_viewer.ppma","mcu_temperature.ppma","stopwatch.ppma","calculator.ppma","spec_an.ppma"):
            b=member(z,name);p=f/"application"/name;a=p.read_bytes()
            require(len(a)>=88 and len(a)%4==0 and sum(x[0] for x in struct.iter_unpack("<I",a))%2**32==0,"PPMA checksum "+name)
            require(struct.unpack_from("<II",a,8)==(t["header"],int(t["version_md5"],16)),"PPMA version "+name)
            r["stock_ppma"][name]={"official_sha256":hashlib.sha256(b).hexdigest(),"local_sha256":sha(p),"match":a==b}
    sd.unlink()
    require(all(v["match"] for v in r["stock_ppma"].values()),"stock PPMA mismatch")
    r["status"]="N261211_CLEAN_REFERENCE_PASS"
    (out/"reference_manifest.json").write_text(json.dumps(r,indent=2)+"\n")
    print(json.dumps(r,indent=2))
if __name__=="__main__":
    try:
        if sys.argv[1:]==["source"]:source()
        elif not sys.argv[1:]:main()
        else:raise ValueError("usage: qualify_reference.py [source]")
    except Exception as e:
        out.mkdir(exist_ok=True)
        (out/"failure.txt").write_text(str(e)+"\n")
        raise
