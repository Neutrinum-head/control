#!/usr/bin/env python3
"""Build compact practical matrix from independently validated raw evidence.

Nominal approximate dBm and terminated integrated floor only. No ENBW.
Output is exclusive-create staging file, never installed automatically.
"""
import argparse
import hashlib
import json
import math
import os
import tempfile
import zipfile
from pathlib import Path
import struct
import rfcal_grid_compile as grid

CODES=(1,2,5,10,20,50,100,200,500,1000,2000,4000,8000,12000,16000,20000,
       23100,23200,23300,25700,25800,25900,30000,35000,40000,45000,50000,55000,60000)
NA=-32768

def require(ok,msg):
    if not ok:
        raise ValueError(msg)

def checksum(b):
    h=2166136261
    for x in b:
        h=((h^x)*16777619)&0xffffffff
    return h

def noise_samples(rows,previous,batched):
    require(type(rows) is list and len(rows)==32,"wide sample count")
    epoch=None
    transaction=0
    for r in rows:
        e=grid.sample(r,0,0 if batched else previous)
        require(r["SourceNominal"]=="OFF","wide noise is terminated only")
        if batched:
            if epoch is None:
                require(e>previous,"stale batch epoch")
                epoch=e
            require(e==epoch and r["Transaction"]>transaction,"mixed/replayed batch")
            transaction=r["Transaction"]
        else:
            previous=e
    return epoch if batched else previous

def wide_noise(d,device):
    grid.fields(d,("Schema","DeviceId","Board","SDK","RateHz","Dc","TerminationConfirmed","EndAck","Contexts"))
    require(d["Schema"] in ("NEPTUN_TERMINATED_WIDE_RAW_1","NEPTUN_TERMINATED_WIDE_RAW_2") and d["DeviceId"]==device
            and d["Board"]=="PRALINE" and d["SDK"]==grid.SDK,"wide identity")
    require(type(d["RateHz"]) is int and d["RateHz"]==20000000 and type(d["Dc"]) is int and d["Dc"]==2
            and d["TerminationConfirmed"] is True and d["EndAck"] is True,"wide context/termination")
    expected=[(f,l,v,a) for f in CODES for a in (0,1) for l in range(0,41,8) for v in range(0,63,2)]
    require(type(d["Contexts"]) is list and len(d["Contexts"])==len(expected),"wide inventory")
    result={};previous=0
    for x,key in zip(d["Contexts"],expected):
        grid.fields(x,("Code","Lna","Vga","Amp","Stable","Observations"))
        require(tuple(x[k] for k in ("Code","Lna","Vga","Amp"))==key
                and all(type(x[k]) is int for k in ("Code","Lna","Vga","Amp")),"wide context order")
        rows=x["Observations"]
        previous=noise_samples(rows,previous,d["Schema"]=="NEPTUN_TERMINATED_WIDE_RAW_2")
        levels=sorted(r["DB10"] for r in rows)
        stable=levels[-1]-levels[0]<=30
        require(type(x["Stable"]) is bool and x["Stable"]==stable,"wide stability")
        f,l,v,a=key
        result[(f,a,(l//8)*32+v//2)]=math.trunc((levels[15]+levels[16])/2) if stable else NA
    return result

def encode(rows):
    require(0<len(rows)<=60000,"matrix count")
    b=bytearray()
    for (f,a,g),(k,n) in sorted(rows.items()):
        require(all(type(x) is int for x in (f,a,g,k,n))
                and 1<=f<=60000 and 0<=a<=1 and 0<=g<192,"matrix key")
        require((k==NA or -3000<=k<=3000) and (n==NA or -1600<=n<=31),"matrix value")
        b+=struct.pack("<HBBhh",f,g,a,k,n)
    head=struct.pack("<4sIIII",b"NPM1",len(rows),checksum(b),20000000,0x5a2d755e)
    return head+struct.pack("<I",checksum(head))+b

def wide_gain(d):
    # Offline admission only. Existing Wide USB is terminated noise only.
    # This schema does not authorize any RF source command.
    grid.fields(d, ("Schema","DeviceId","Board","SDK","Generator","AttDb",
                    "RateHz","Dc","EndAck","OffAck","Contexts"))
    require(d["Schema"]=="NEPTUN_GAIN_WIDE_RAW_1" and d["Board"]=="PRALINE"
            and d["SDK"]==grid.SDK and d["Generator"]=="tinySA4_v1.4-354-gd17726a",
            "wide gain identity")
    require(d["EndAck"] is True and d["OffAck"] is True,"wide gain session completion")
    require(type(d["RateHz"]) is int and d["RateHz"]==20000000
            and type(d["Dc"]) is int and d["Dc"]==2,"wide gain geometry")
    att=d["AttDb"]
    grid.plan(att)
    expected=((f,l,v,a) for f in CODES for a in (0,1)
              for l in range(0,41,8) for v in range(0,63,2))
    contexts=d["Contexts"]
    require(type(contexts) is list and len(contexts)==len(CODES)*384,"wide gain inventory")
    result={};previous=0
    for x,key in zip(contexts,expected):
        grid.fields(x,("Code","Lna","Vga","Amp","WidthHz","SourceMode",
                       "ReferenceId","Qualified","Observations"))
        require(all(type(x[k]) is int for k in ("Code","Lna","Vga","Amp"))
                and tuple(x[k] for k in ("Code","Lna","Vga","Amp"))==key,
                "wide gain context order")
        f,l,v,a=key
        require(type(x["WidthHz"]) is int and x["WidthHz"]==(100000 if f<10 else 1000000),
                "wide gain measurement width")
        mode=x["SourceMode"]
        if mode=="UNAVAILABLE":
            require(x["ReferenceId"] is None and x["Qualified"] is False
                    and x["Observations"]==[],"unavailable source context")
            correction=NA
        else:
            require(mode in (("SINE",) if f<=9000 else ("SQUARE","MIXER")),
                    "source mode/frequency mismatch")
            # Reference identifier records provenance, not physical truth.
            require(type(x["ReferenceId"]) is str and bool(x["ReferenceId"].strip()),
                    "source reference identity")
            r,previous=grid.compile_context_observations(x,att,previous)
            correction=r.get("nominal_offset_db10",NA)
        result[(f,a,(l//8)*32+v//2)]=(correction,NA)
    return result

def build(raw_gain,raw_noise):
    gain=json.loads(raw_gain) if raw_gain else None
    noise=json.loads(raw_noise) if raw_noise else None
    require(gain is not None or noise is not None,"no input evidence")
    device=(gain or noise)["DeviceId"]
    require(type(device) is str and bool(device.strip()) and device!="SYNTHETIC_SELFTEST","device ID")
    rows={}
    if gain is not None:
        if gain.get("Schema")=="NEPTUN_GAIN_WIDE_RAW_1":
            rows.update(wide_gain(gain))
        else:
            draft=grid.compile_evidence(gain)
            for r in grid.practical_matrix(draft)["matrix_rows"]:
                key=(r["frequency_hz"]//100000,0,r["lna_db"]//8*32+r["vga_db"]//2)
                rows[key]=(NA if r["correction_db10"] is None else r["correction_db10"],NA)
    if noise is not None:
        require(noise["DeviceId"]==device,"noise device mismatch")
        if noise["Schema"] in ("NEPTUN_TERMINATED_WIDE_RAW_1","NEPTUN_TERMINATED_WIDE_RAW_2"):
            floors=wide_noise(noise,device)
        else:
            refs=grid.compile_terminated(noise,device)
            floors={(r["frequency_hz"]//100000,0,r["lna_db"]//8*32+r["vga_db"]//2):
                    NA if r["integrated_floor_db10"] is None else r["integrated_floor_db10"] for r in refs}
        for key,n in floors.items():
            rows[key]=(rows.get(key,(NA,NA))[0],n)
    return encode(rows),dict(device_id=device,rows=len(rows),
        expected_wide_rows=len(CODES)*384,
        physical_calibration_qualified=False,production_installable=False,
        amplitude_rows=sum(k!=NA for k,n in rows.values()),noise_rows=sum(n!=NA for k,n in rows.values()),
        gain_sha256=hashlib.sha256(raw_gain).hexdigest() if raw_gain else None,
        noise_sha256=hashlib.sha256(raw_noise).hexdigest() if raw_noise else None)

def matrix_inventory(payload):
    # Independent decoder: validate the exact existing NPM1 wire contract.
    require(24<=len(payload)<=24+60000*8,"matrix size")
    magic,count,digest,rate,sdk,header=struct.unpack_from("<4sIIIII",payload)
    require(magic==b"NPM1" and rate==20000000 and sdk==0x5a2d755e,
            "matrix identity")
    require(0<count<=60000 and len(payload)==24+8*count,"matrix length")
    require(checksum(payload[:20])==header and checksum(payload[24:])==digest,
            "matrix checksum")
    previous=0;amplitude=noise=0
    for f,g,a,k,n in struct.iter_unpack("<HBBhh",payload[24:]):
        require(1<=f<=60000 and g<192 and a<=1,"matrix key")
        rank=(f<<9)|(a<<8)|g
        require(rank>previous,"matrix order")
        previous=rank
        require(k==NA or -3000<=k<=3000,"matrix correction")
        require(n==NA or -1600<=n<=31,"matrix noise")
        amplitude+=k!=NA;noise+=n!=NA
    return dict(rows=count,amplitude_rows=amplitude,noise_rows=noise)

def verify_package(path, device, *, synthetic=False):
    """Read-only admission of staging archive; not a device installation."""
    require(type(device) is str and bool(device.strip()),"expected device ID")
    require(device!="SYNTHETIC_SELFTEST" or synthetic,"synthetic evidence")
    with zipfile.ZipFile(path) as z:
        require(len(z.infolist())==2 and set(z.namelist())=={"CAL_MATRIX.BIN","MANIFEST.json"},
                "staging inventory")
        require(z.getinfo("CAL_MATRIX.BIN").file_size<=480024
                and z.getinfo("MANIFEST.json").file_size<=16384,"staging bounds")
        payload=z.read("CAL_MATRIX.BIN")
        def unique(pairs):
            d={}
            for k,v in pairs:
                require(k not in d,"duplicate manifest field");d[k]=v
            return d
        receipt=json.loads(z.read("MANIFEST.json"),object_pairs_hook=unique)
    require(type(receipt) is dict and receipt.get("device_id")==device,"device mismatch")
    require(receipt.get("physical_calibration_qualified") is False
            and receipt.get("production_installable") is False,"staging scope")
    require(receipt.get("matrix_sha256")==hashlib.sha256(payload).hexdigest(),"matrix receipt digest")
    for k,v in matrix_inventory(payload).items():
        require(type(receipt.get(k)) is int and receipt[k]==v,"matrix manifest inventory")
    require(type(receipt.get("expected_wide_rows")) is int
            and receipt["expected_wide_rows"]==len(CODES)*384,"wide inventory")
    for k in ("gain_sha256","noise_sha256"):
        v=receipt.get(k)
        require(v is None or (type(v) is str and len(v)==64 and
                all(c in "0123456789abcdef" for c in v)),"evidence digest syntax")
    require(synthetic or receipt.get("gain_sha256") or receipt.get("noise_sha256"),
            "missing evidence provenance")
    return receipt

def package(output, payload, receipt):
    """Single durable staging container; never writes a live SD profile."""
    require(output.name=="NEPTUN_CAL_MATRIX_STAGING.zip","staging package name")
    require(receipt.get("physical_calibration_qualified") is False
            and receipt.get("production_installable") is False,"staging scope")
    require(receipt["matrix_sha256"]==hashlib.sha256(payload).hexdigest(),"matrix receipt digest")
    manifest=(json.dumps(receipt,sort_keys=True,indent=2,allow_nan=False)+"\n").encode("utf-8")
    entries={"CAL_MATRIX.BIN":payload,"MANIFEST.json":manifest}
    # Exclusive creation: never replace any existing archive.
    with output.open("xb") as f:
        with zipfile.ZipFile(f,"w",compression=zipfile.ZIP_DEFLATED) as z:
            for name,raw in entries.items():z.writestr(name,raw)
        f.flush()
        os.fsync(f.fileno())
    with zipfile.ZipFile(output) as z:
        require(z.testzip() is None and len(z.namelist())==len(entries)
                and set(z.namelist())==set(entries),"staging inventory/CRC")
        require(all(z.read(name)==raw for name,raw in entries.items()),"staging readback")

def selftest():
    b=encode({(1000,0,72):(-128,-589),(2000,0,72):(-148,-609),(3000,0,72):(NA,-629)})
    require(len(b)==48 and b[:4]==b"NPM1","layout")
    require(struct.unpack_from("<HBBhh",b,24)==(1000,72,0,-128,-589),"cell")
    require(checksum(b[24:])==struct.unpack_from("<I",b,8)[0],"digest")
    for bad in ({},{(60001,0,0):(0,0)},{(1,0,192):(0,0)},{(1,0,0):(9999,0)}):
        try:encode(bad)
        except ValueError:pass
        else:raise AssertionError("invalid row admitted")
    try:build(json.dumps(grid.fixture()).encode(),None)
    except ValueError:pass
    else:raise AssertionError("synthetic input admitted")
    samples=[dict(SourceNominal="OFF",AttDb=0,RxNominal=None,RawDBFS=-59.5,
                  DB10=-595,Epoch=17,Transaction=i+1,Coverage=2056,Rails=0,
                  ADCsum=882,ADCpeak=13) for i in range(32)]
    require(noise_samples(samples,16,True)==17,"batch identity")
    for bad,previous in ((samples,17),(samples[:-1],16),
        (samples[:16]+[dict(samples[16],Transaction=16)]+samples[17:],16),
        (samples[:16]+[dict(samples[16],Epoch=18)]+samples[17:],16),
        (samples[:16]+[dict(samples[16],Rails=1)]+samples[17:],16)):
        try:noise_samples(bad,previous,True)
        except ValueError:pass
        else:raise AssertionError("invalid batch admitted")
    singles=[dict(r,Epoch=i+17,Transaction=1) for i,r in enumerate(samples)]
    require(noise_samples(singles,16,False)==48,"legacy single identity")
    try:noise_samples(samples,16,False)
    except ValueError:pass
    else:raise AssertionError("batch accepted as legacy")
    # Complete inventory, two synthetic measured contexts; never export.
    wide=dict(Schema="NEPTUN_GAIN_WIDE_RAW_1",DeviceId="SYNTHETIC_SELFTEST",
              Board="PRALINE",SDK=grid.SDK,Generator="tinySA4_v1.4-354-gd17726a",
              AttDb=0,RateHz=20000000,Dc=2,EndAck=True,OffAck=True,Contexts=[])
    for f in CODES:
        for a in (0,1):
            for l in range(0,41,8):
                for v in range(0,63,2):
                    wide["Contexts"].append(dict(Code=f,Lna=l,Vga=v,Amp=a,
                        WidthHz=100000 if f<10 else 1000000,SourceMode="UNAVAILABLE",
                        ReferenceId=None,Qualified=False,Observations=[]))
    fixture=grid.fixture()["Contexts"][0]["Observations"]
    for index,mode,shift in ((0,"SINE",0),(-1,"SQUARE",4)):
        ctx=wide["Contexts"][index]
        ctx.update(SourceMode=mode,ReferenceId="synthetic",Qualified=True,
                   Observations=[dict(r,Epoch=r["Epoch"]+shift) for r in fixture])
    measured=wide_gain(wide)
    require(len(measured)==11136 and measured[(1,0,0)][0]!=NA
            and measured[(60000,1,191)][0]!=NA and measured[(1,1,0)][0]==NA,
            "wide both AMP states and explicit unavailable")
    require(len(encode(measured))==89112,"wide encoded size")
    for key,bad in (("WidthHz",1000000),("Amp",1),("SourceMode","MIXER"),
                    ("ReferenceId",None),("Qualified",False)):
        ctx=wide["Contexts"][0];prior=ctx[key];ctx[key]=bad
        try:wide_gain(wide)
        except ValueError:pass
        else:raise AssertionError("invalid wide gain admitted: "+key)
        finally:ctx[key]=prior
    try:build(json.dumps(wide).encode(),None)
    except ValueError:pass
    else:raise AssertionError("synthetic wide evidence exported")
    # Staging package test stays in a private temporary directory.
    with tempfile.TemporaryDirectory() as tmp:
        path=Path(tmp)/"NEPTUN_CAL_MATRIX_STAGING.zip"
        receipt=dict(device_id="SYNTHETIC_SELFTEST",rows=3,amplitude_rows=2,noise_rows=3,
                     expected_wide_rows=len(CODES)*384,gain_sha256=None,noise_sha256=None,
                     physical_calibration_qualified=False,production_installable=False,
                     matrix_sha256=hashlib.sha256(b).hexdigest())
        package(path,b,receipt)
        require(verify_package(path,"SYNTHETIC_SELFTEST",synthetic=True)==receipt,"package admission")
        for device,synthetic in (("other",True),("SYNTHETIC_SELFTEST",False)):
            try:verify_package(path,device,synthetic=synthetic)
            except ValueError:pass
            else:raise AssertionError("invalid device admitted")
        for i in range(len(b)):
            corrupted=bytearray(b);corrupted[i]^=1
            try:matrix_inventory(corrupted)
            except ValueError:pass
            else:raise AssertionError("matrix corruption admitted")
        original=path.read_bytes()
        try:package(path,b,receipt)
        except FileExistsError:pass
        else:raise AssertionError("staging overwrite")
        require(path.read_bytes()==original,"staging old archive unchanged")
        for bad in (dict(receipt,matrix_sha256="0"*64),dict(receipt,production_installable=True)):
            try:package(path,b,bad)
            except ValueError:pass
            else:raise AssertionError("bad receipt admitted")
    print("RFCAL_MATRIX_COMPILER_HOST_PASS exact binary format, batch identity, invalid input and staging package")
    return b

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--gain",type=Path);p.add_argument("--noise",type=Path)
    p.add_argument("--output",type=Path);p.add_argument("--package",type=Path)
    p.add_argument("--verify-package",type=Path);p.add_argument("--device-id")
    p.add_argument("--selftest",action="store_true")
    p.add_argument("--fixture-output",type=Path)
    a=p.parse_args()
    if a.selftest:
        require(not any((a.gain,a.noise,a.output,a.package,a.verify_package,a.device_id)),"selftest mode")
        b=selftest()
        if a.fixture_output:
            require(a.fixture_output.name.endswith(".synthetic.fixture"),"fixture suffix")
            with a.fixture_output.open("xb") as f:f.write(b)
        return
    if a.verify_package:
        require(a.device_id and not any((a.gain,a.noise,a.output,a.package,a.fixture_output)),
                "read-only package verification requires expected device ID")
        print(json.dumps(verify_package(a.verify_package,a.device_id),indent=2))
        print("STAGING VERIFIED; NOT AUTHORIZED FOR INSTALLATION")
        return
    require(not a.device_id,"device ID only for package verification")
    require(bool(a.output)!=bool(a.package) and not a.fixture_output,"choose one staging output")
    require(not a.output or a.output.name=="CAL_MATRIX.BIN","staging output name")
    require(not a.package or a.package.name=="NEPTUN_CAL_MATRIX_STAGING.zip","staging package name")
    b,receipt=build(a.gain.read_bytes() if a.gain else None,a.noise.read_bytes() if a.noise else None)
    receipt["matrix_sha256"]=hashlib.sha256(b).hexdigest()
    if a.package:
        package(a.package,b,receipt)
        require(verify_package(a.package,receipt["device_id"])==receipt,"independent package readback")
    else:
        with a.output.open("xb") as f:
            f.write(b);f.flush();os.fsync(f.fileno())
        require(a.output.read_bytes()==b,"matrix readback")
    print(json.dumps(receipt,indent=2))
    print("PRACTICAL MATRIX STAGED; physical calibration NOT QUALIFIED")

if __name__=="__main__":
    main()
