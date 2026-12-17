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
CODES_EXT=CODES+(65000,70000)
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
    require(d["Schema"] in ("NEPTUN_TERMINATED_WIDE_RAW_1","NEPTUN_TERMINATED_WIDE_RAW_2","NEPTUN_TERMINATED_WIDE_RAW_3") and d["DeviceId"]==device
            and d["Board"]=="PRALINE" and d["SDK"]==grid.SDK,"wide identity")
    require(type(d["RateHz"]) is int and d["RateHz"]==20000000 and type(d["Dc"]) is int and d["Dc"]==2
            and d["TerminationConfirmed"] is True and d["EndAck"] is True,"wide context/termination")
    codes=CODES_EXT if d['Schema']=='NEPTUN_TERMINATED_WIDE_RAW_3' else CODES
    expected=[(f,l,v,a) for f in codes for a in (0,1) for l in range(0,41,8) for v in range(0,63,2)]
    require(type(d["Contexts"]) is list and len(d["Contexts"])==len(expected),"wide inventory")
    result={};previous=0
    for x,key in zip(d["Contexts"],expected):
        grid.fields(x,("Code","Lna","Vga","Amp","Stable","Observations"))
        require(tuple(x[k] for k in ("Code","Lna","Vga","Amp"))==key
                and all(type(x[k]) is int for k in ("Code","Lna","Vga","Amp")),"wide context order")
        rows=x["Observations"]
        previous=noise_samples(rows,previous,d["Schema"]!="NEPTUN_TERMINATED_WIDE_RAW_1")
        levels=sorted(r["DB10"] for r in rows)
        stable=levels[-1]-levels[0]<=30
        require(type(x["Stable"]) is bool and x["Stable"]==stable,"wide stability")
        f,l,v,a=key
        result[(f,a,(l//8)*32+v//2)]=math.trunc((levels[15]+levels[16])/2) if stable else NA
    return result

def encode(rows):
    require(0<len(rows)<=60000,"matrix count")
    b=bytearray()
    extended=any(f>60000 for f,a,g in rows)
    for (f,a,g),(k,n) in sorted(rows.items()):
        require(all(type(x) is int for x in (f,a,g,k,n))
                and 1<=f<=70000 and 0<=a<=1 and 0<=g<192,"matrix key")
        require((k==NA or -3000<=k<=3000) and (n==NA or -1600<=n<=31),"matrix value")
        b+=struct.pack("<HBBhh",f&65535,g,a|((f>>16)<<1),k,n)
    head=struct.pack("<4sIIII",b"NPM2" if extended else b"NPM1",len(rows),checksum(b),20000000,0x5a2d755e)
    return head+struct.pack("<I",checksum(head))+b

def wide_gain(d):
    # Offline admission only. Existing Wide USB is terminated noise only.
    # This schema does not authorize any RF source command.
    high=d.get("Schema")=="NEPTUN_GAIN_WIDE_RAW_3"
    keys=("Schema","DeviceId","Board","SDK","Generator","AttDb",
          "RateHz","Dc","EndAck","OffAck","Contexts")
    grid.fields(d,keys+("HighGainConfirmed",) if high else keys)
    require(not high or d["HighGainConfirmed"] is True,"high gain confirmation")
    require(d["Schema"] in ("NEPTUN_GAIN_WIDE_RAW_1","NEPTUN_GAIN_WIDE_RAW_2","NEPTUN_GAIN_WIDE_RAW_3") and d["Board"]=="PRALINE"
            and d["SDK"]==grid.SDK and d["Generator"]=="tinySA4_v1.4-354-gd17726a",
            "wide gain identity")
    require(d["EndAck"] is True and d["OffAck"] is True,"wide gain session completion")
    require(type(d["RateHz"]) is int and d["RateHz"]==20000000
            and type(d["Dc"]) is int and d["Dc"]==2,"wide gain geometry")
    att=d["AttDb"]
    if high:grid.high_gain_plan(att,0,0,0)
    else:grid.plan(att)
    codes=CODES if d['Schema']=='NEPTUN_GAIN_WIDE_RAW_1' else CODES_EXT
    expected=((f,l,v,a) for f in codes for a in (0,1)
              for l in range(0,41,8) for v in range(0,63,2))
    contexts=d["Contexts"]
    require(type(contexts) is list and len(contexts)==len(codes)*384,"wide gain inventory")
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
            require(mode in (("SINE",) if f<=9000 else ("SQUARE","MIXER") if f<=60000 else ("MIXER",)),
                    "source mode/frequency mismatch")
            # Reference identifier records provenance, not physical truth.
            require(type(x["ReferenceId"]) is str and bool(x["ReferenceId"].strip()),
                    "source reference identity")
            bounds=grid.high_gain_plan(att,l,v,a) if high else None
            if high:
                require(bounds is not None and x["ReferenceId"]=="ZS407_OPERATOR_VERIFIED_GAIN_PATH",
                        "high gain context admission")
            r,previous=grid.compile_context_observations(x,att,previous,bounds)
            correction=r.get("nominal_offset_db10",NA)
        result[(f,a,(l//8)*32+v//2)]=(correction,NA)
    return result

def native_noise_floors(payload):
    # Native NOISE_NEW.BIN is an operator-paired result, not a device ID.
    # Verify every row and the exact autonomous inventory before reusing N.
    inventory=matrix_inventory(payload)
    require(payload[:4]==b"NPM2" and inventory["rows"]==len(CODES_EXT)*384
            and inventory["amplitude_rows"]==0,"native noise inventory")
    expected=((f,a,g) for f in CODES_EXT for a in (0,1) for g in range(192))
    floors={}
    for (f,g,a,k,n),key in zip(struct.iter_unpack("<HBBhh",payload[24:]),expected):
        require((f|((a&2)<<15),a&1,g)==key and k==NA
                and (n==NA or -1200<=n<=-150),"native noise context/value")
        floors[key]=n
    require(any(n!=NA for n in floors.values()),"no valid native noise")
    return floors

def build(raw_gain,raw_noise,*,native_noise=None,device_id=None):
    gain=json.loads(raw_gain) if raw_gain else None
    noise=json.loads(raw_noise) if raw_noise else None
    require(native_noise is None or (noise is None and device_id),"native noise requires explicit pairing; no mixed noise inputs")
    require(gain is not None or noise is not None or native_noise is not None,"no input evidence")
    device=(gain or noise)["DeviceId"] if gain is not None or noise is not None else device_id
    require(device_id is None or device_id==device,"paired device mismatch")
    require(type(device) is str and bool(device.strip()) and device!="SYNTHETIC_SELFTEST","device ID")
    rows={}
    if gain is not None:
        if gain.get("Schema") in ("NEPTUN_GAIN_WIDE_RAW_1","NEPTUN_GAIN_WIDE_RAW_2","NEPTUN_GAIN_WIDE_RAW_3"):
            rows.update(wide_gain(gain))
        else:
            draft=grid.compile_evidence(gain)
            for r in grid.practical_matrix(draft)["matrix_rows"]:
                key=(r["frequency_hz"]//100000,0,r["lna_db"]//8*32+r["vga_db"]//2)
                rows[key]=(NA if r["correction_db10"] is None else r["correction_db10"],NA)
    if noise is not None:
        require(noise["DeviceId"]==device,"noise device mismatch")
        if noise["Schema"] in ("NEPTUN_TERMINATED_WIDE_RAW_1","NEPTUN_TERMINATED_WIDE_RAW_2","NEPTUN_TERMINATED_WIDE_RAW_3"):
            floors=wide_noise(noise,device)
        else:
            refs=grid.compile_terminated(noise,device)
            floors={(r["frequency_hz"]//100000,0,r["lna_db"]//8*32+r["vga_db"]//2):
                    NA if r["integrated_floor_db10"] is None else r["integrated_floor_db10"] for r in refs}
        for key,n in floors.items():
            rows[key]=(rows.get(key,(NA,NA))[0],n)
    if native_noise is not None:
        for key,n in native_noise_floors(native_noise).items():
            rows[key]=(rows.get(key,(NA,NA))[0],n)
    receipt=dict(device_id=device,rows=len(rows),
        expected_wide_rows=len(CODES_EXT if any(f>60000 for f,a,g in rows) else CODES)*384,
        physical_calibration_qualified=False,production_installable=False,
        amplitude_rows=sum(k!=NA for k,n in rows.values()),noise_rows=sum(n!=NA for k,n in rows.values()),
        gain_sha256=hashlib.sha256(raw_gain).hexdigest() if raw_gain else None,
        noise_sha256=hashlib.sha256(native_noise if native_noise is not None else raw_noise).hexdigest()
            if native_noise is not None or raw_noise else None)
    if native_noise is not None:
        receipt["noise_provenance"]="NATIVE_NPM2_OPERATOR_PAIRED"
    return encode(rows),receipt

def matrix_inventory(payload):
    # Independent decoder: validate the exact existing NPM1 wire contract.
    require(24<=len(payload)<=24+60000*8,"matrix size")
    magic,count,digest,rate,sdk,header=struct.unpack_from("<4sIIIII",payload)
    require(magic in (b"NPM1",b"NPM2") and rate==20000000 and sdk==0x5a2d755e,
            "matrix identity")
    require(0<count<=60000 and len(payload)==24+8*count,"matrix length")
    require(checksum(payload[:20])==header and checksum(payload[24:])==digest,
            "matrix checksum")
    previous=0;amplitude=noise=0
    for f,g,a,k,n in struct.iter_unpack("<HBBhh",payload[24:]):
        require(a<=(1 if magic==b"NPM1" else 3),"matrix extension bits")
        f|=(a&2)<<15
        a&=1
        require(1<=f<=(60000 if magic==b"NPM1" else 70000) and g<192,"matrix key")
        rank=(f<<9)|(a<<8)|g
        require(rank>previous,"matrix order")
        previous=rank
        require(k==NA or -3000<=k<=3000,"matrix correction")
        require(n==NA or -1600<=n<=31,"matrix noise")
        amplitude+=k!=NA;noise+=n!=NA
    return dict(rows=count,amplitude_rows=amplitude,noise_rows=noise)

def validate_receipt(payload, receipt, device, *, synthetic=False):
    require(type(receipt) is dict and receipt.get("device_id")==device,"device mismatch")
    require(receipt.get("physical_calibration_qualified") is False
            and receipt.get("production_installable") is False,"staging scope")
    require(receipt.get("matrix_sha256")==hashlib.sha256(payload).hexdigest(),"matrix receipt digest")
    for k,v in matrix_inventory(payload).items():
        require(type(receipt.get(k)) is int and receipt[k]==v,"matrix manifest inventory")
    require(type(receipt.get("expected_wide_rows")) is int
            and receipt["expected_wide_rows"]==len(CODES_EXT if payload[:4]==b"NPM2" else CODES)*384,"wide inventory")
    for k in ("gain_sha256","noise_sha256"):
        v=receipt.get(k)
        require(v is None or (type(v) is str and len(v)==64 and
                all(c in "0123456789abcdef" for c in v)),"evidence digest syntax")
    require(synthetic or receipt.get("gain_sha256") or receipt.get("noise_sha256"),
            "missing evidence provenance")
    return receipt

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
    return validate_receipt(payload,receipt,device,synthetic=synthetic)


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

def prepare_import(root, archive, device, *, synthetic=False):
    """Export two files for explicit local operator-paired import.
    The token identifies the owner's label, NOT a hardware serial.
    Never write active slots or replace an existing staging file.
    """
    receipt=verify_package(archive,device,synthetic=synthetic)
    with zipfile.ZipFile(archive) as z:
        payload=z.read("CAL_MATRIX.BIN")
    validate_receipt(payload,receipt,device,synthetic=synthetic)
    token=int.from_bytes(hashlib.sha256(device.encode("utf-8")).digest()[:8],"little")
    require(token!=0,"zero pairing token")
    marker=struct.pack("<4sIQIII",b"NPA1",1,token,len(payload),
                       struct.unpack_from("<I",payload,8)[0],0x5a2d755e)
    marker+=struct.pack("<I",checksum(marker))
    require(root.is_dir(),"existing import output directory")
    files=((root/"IMPORT.BIN",payload),(root/"IMPORT.OK",marker))
    require(not any(path.exists() for path,raw in files),"preserve existing import")
    for path,raw in files:
        with path.open("xb") as f:
            f.write(raw);f.flush();os.fsync(f.fileno())
        require(path.read_bytes()==raw,"import readback")
    return "%016X" % token

# NPG1 is an offline staging envelope. It does not grant installation or
# hardware identity: device_id remains the operator's unverified label.
GEN_HEADER=struct.Struct('<4sIIII32sI')
GEN_NAMES=('MATRIX_A.STG','MATRIX_B.STG')
GEN_MAX=GEN_HEADER.size+480024+16384

def generation_encode(payload, receipt, revision):
    require(type(revision) is int and 0<revision<=0xffffffff,'generation revision')
    require(type(receipt) is dict and type(receipt.get('device_id')) is str and
            bool(receipt['device_id'].strip()),'generation device label')
    validate_receipt(payload,receipt,receipt['device_id'],
                     synthetic=receipt['device_id']=='SYNTHETIC_SELFTEST')
    meta=json.dumps(receipt,sort_keys=True,separators=(',',':'),allow_nan=False).encode('utf-8')
    require(0<len(meta)<=16384,'generation metadata size')
    body=payload+meta
    head=GEN_HEADER.pack(b'NPG1',revision,len(payload),len(meta),checksum(body),
                         hashlib.sha256(receipt['device_id'].encode('utf-8')).digest(),0)
    return head[:-4]+struct.pack('<I',checksum(head[:-4]))+body

def generation_decode(data, device):
    require(device is None or (type(device) is str and bool(device.strip())),
            'expected generation device label')
    require(GEN_HEADER.size<=len(data)<=GEN_MAX,'generation size')
    magic,rev,n,m,digest,identity,headsum=GEN_HEADER.unpack_from(data)
    require(magic==b'NPG1' and rev>0 and 24<=n<=480024 and 0<m<=16384 and
            len(data)==GEN_HEADER.size+n+m,'generation layout')
    require(checksum(data[:GEN_HEADER.size-4])==headsum,'generation header checksum')
    body=data[GEN_HEADER.size:]
    require(checksum(body)==digest,'generation payload checksum')
    payload,meta=body[:n],body[n:]
    receipt=json.loads(meta)
    require(type(receipt) is dict and type(receipt.get('device_id')) is str,'generation metadata identity')
    label=receipt['device_id']
    require(device is None or label==device,'generation device label mismatch')
    require(identity==hashlib.sha256(label.encode('utf-8')).digest(),'generation identity digest')
    require(generation_encode(payload,receipt,rev)==data,'noncanonical or invalid generation')
    return rev,payload,receipt

def select_generation(root, device):
    """Read-only selection. Malformed slot is recoverable, I/O errors are not."""
    valid=[];present=0
    for i,name in enumerate(GEN_NAMES):
        path=root/name
        if path.is_symlink():raise ValueError('generation symlink')
        try:
            with path.open('rb') as f:data=f.read(GEN_MAX+1)
        except FileNotFoundError:continue
        present+=1
        try:rev,_,receipt=generation_decode(data,None)
        except (ValueError,UnicodeError,struct.error,TypeError,KeyError):continue
        require(receipt['device_id']==device,'foreign valid generation; preserve both slots')
        valid.append((rev,i,data))
    require(valid or not present,'no recoverable generation; preserve both slots')
    if len(valid)==2 and valid[0][0]==valid[1][0]:
        require(valid[0][2]==valid[1][2],'conflicting generation revisions')
    return max(valid,key=lambda x:x[0]) if valid else None

def stage_generation(root, package_path, device, *, synthetic=False):
    """A/B journal for PC staging only; never writes CAL_MATRIX.BIN or active SD paths."""
    require(root.name=='RF_CAL_STAGING' and root.is_dir() and not root.is_symlink(),'dedicated staging directory required')
    receipt=verify_package(package_path,device,synthetic=synthetic)
    with zipfile.ZipFile(package_path) as z:payload=z.read('CAL_MATRIX.BIN')
    # Verify again when encoding, including the original receipt SHA.
    lock=root/'WRITER.LOCK'
    with lock.open('xb'):
        pass
    try:
        active=select_generation(root,device)
        rev=active[0]+1 if active else 1
        slot=active[1]^1 if active else 0
        blob=generation_encode(payload,receipt,rev)
        target=root/GEN_NAMES[slot]
        # Temp file shares the filesystem with the destination. Only the
        # inactive generation can be replaced; never overwrite active.
        with tempfile.NamedTemporaryFile(dir=root,prefix='NPG1_',suffix='.tmp',delete=False) as f:
            tmp=Path(f.name)
            try:f.write(blob);f.flush();os.fsync(f.fileno())
            except BaseException:
                f.close();tmp.unlink();raise
        try:
            require(tmp.read_bytes()==blob,'generation readback')
            generation_decode(blob,device)
            os.replace(tmp,target)
            if os.name=='posix':
                fd=os.open(root,os.O_RDONLY)
                try:os.fsync(fd)
                finally:os.close(fd)
            selected=select_generation(root,device)
            require(selected is not None and selected==(rev,slot,blob),'generation selection readback')
            return rev
        finally:
            if tmp.exists():tmp.unlink()
    finally:
        lock.unlink()

def selftest():
    b=encode({(1000,0,72):(-128,-589),(2000,0,72):(-148,-609),(3000,0,72):(NA,-629)})
    require(len(b)==48 and b[:4]==b"NPM1","layout")
    require(struct.unpack_from("<HBBhh",b,24)==(1000,72,0,-128,-589),"cell")
    require(checksum(b[24:])==struct.unpack_from("<I",b,8)[0],"digest")
    for bad in ({},{(70001,0,0):(0,0)},{(1,0,192):(0,0)},{(1,0,0):(9999,0)}):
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
    # Independently prove all gain/AMP context windows and their limits.
    for att in grid.ATT+(50,60,70,80):
        plans=[grid.high_gain_plan(att,l,v,a) for a in (0,1)
               for l in range(0,41,8) for v in range(0,63,2)]
        require(sum(x is not None for x in plans)=={0:84,3:96,6:147,10:169,
            20:226,30:278,40:322,50:353,60:372,70:381,80:384}[att],"high gain inventory")
    require(grid.high_gain_plan(0,40,62,1) is None and
            grid.high_gain_plan(80,40,62,1)==(-70,-60),"high gain boundary")
    testctx={"Qualified":True,"Observations":[dict(r) for r in fixture]}
    for i,row in enumerate(testctx["Observations"]):
        label=row["SourceNominal"]
        if label!="OFF":
            row["SourceNominal"]=str(int(label)-10)
            row["RxNominal"]=int(row["SourceNominal"])-80
        row["AttDb"]=80
    # Existing fixture has two nominal source points 10 dB apart; the
    # independent validator must reject a gap in the 5 dB sweep order.
    try:grid.compile_context_observations(testctx,80,0,(-70,-60))
    except ValueError:pass
    else:raise AssertionError("invalid high gain sweep admitted")
    print("RFCAL_HIGH_GAIN_PLAN_HOST_PASS complete gain/AMP inventory, bounded source and invalid sweep")
    # NPM2 is an extension, not a replacement of legacy NPM1.
    ext=encode({(f,a,g):(-128,-589) for f in CODES_EXT for a in (0,1) for g in range(192)})
    require(ext[:4]==b"NPM2" and len(ext)==24+11904*8 and matrix_inventory(ext)["rows"]==11904,"extended matrix inventory")
    require(struct.unpack_from("<HBBhh",ext,len(ext)-8)==(70000&65535,191,3,-128,-589),"7GHz packed row")
    invalid=bytearray(ext);invalid[:4]=b"NPM1";struct.pack_into("<I",invalid,20,checksum(invalid[:20]))
    try:matrix_inventory(invalid)
    except ValueError:pass
    else:raise AssertionError("legacy accepted extended row")
    native=encode({(f,a,g):(NA,-589) for f in CODES_EXT for a in (0,1) for g in range(192)})
    floors=native_noise_floors(native)
    require(len(floors)==11904 and floors[(70000,1,191)]==-589,"native floor decode")
    merged,receipt_native=build(None,None,native_noise=native,device_id="NATIVE_TEST_ONLY")
    require(merged==native and receipt_native["noise_rows"]==11904
            and receipt_native["noise_provenance"]=="NATIVE_NPM2_OPERATOR_PAIRED","native staging")
    for invalid in (native[:-1],ext,encode({(f,a,g):(NA,-1300) for f in CODES_EXT for a in (0,1) for g in range(192)})):
        try:native_noise_floors(invalid)
        except ValueError:pass
        else:raise AssertionError("invalid native noise admitted")
    try:build(None,None,native_noise=native)
    except ValueError:pass
    else:raise AssertionError("unpaired native noise admitted")
    print("RFCAL_NATIVE_NOISE_REUSE_HOST_PASS 11904 contexts, pairing and invalid payload")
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
        import_dir=Path(tmp)/"IMPORT";import_dir.mkdir()
        token=prepare_import(import_dir,path,"SYNTHETIC_SELFTEST",synthetic=True)
        marker=(import_dir/"IMPORT.OK").read_bytes()
        require(len(marker)==32 and marker[:4]==b"NPA1" and
                int(token,16)==struct.unpack_from("<Q",marker,8)[0] and
                checksum(marker[:28])==struct.unpack_from("<I",marker,28)[0] and
                (import_dir/"IMPORT.BIN").read_bytes()==b,"import receipt")
        try:prepare_import(import_dir,path,"SYNTHETIC_SELFTEST",synthetic=True)
        except ValueError:pass
        else:raise AssertionError("import overwrite")
        # Test real staging I/O, not an active device profile.
        root=Path(tmp)/'RF_CAL_STAGING';root.mkdir()
        require(stage_generation(root,path,'SYNTHETIC_SELFTEST',synthetic=True)==1,'first generation')
        old=(root/GEN_NAMES[0]).read_bytes()
        require(stage_generation(root,path,'SYNTHETIC_SELFTEST',synthetic=True)==2,'second generation')
        new=(root/GEN_NAMES[1]).read_bytes()
        require(generation_decode(new,'SYNTHETIC_SELFTEST')[0]==2,'decode generation')
        for cut in range(len(new)):
            (root/GEN_NAMES[1]).write_bytes(new[:cut])
            require(select_generation(root,'SYNTHETIC_SELFTEST')==(1,0,old),'torn generation recovery')
        for i in range(len(new)):
            damaged=bytearray(new);damaged[i]^=1
            (root/GEN_NAMES[1]).write_bytes(damaged)
            require(select_generation(root,'SYNTHETIC_SELFTEST')==(1,0,old),'corrupt generation recovery')
        (root/GEN_NAMES[1]).write_bytes(new)
        require(select_generation(root,'SYNTHETIC_SELFTEST')==(2,1,new),'reboot selection')
        try:select_generation(root,'OTHER_DEVICE')
        except ValueError:pass
        else:raise AssertionError('foreign device generation admitted')
        other=encode({(1000,0,72):(-120,-589),(2000,0,72):(-148,-609),(3000,0,72):(NA,-629)})
        conflict=generation_encode(other,dict(receipt,matrix_sha256=hashlib.sha256(other).hexdigest()),1)
        (root/GEN_NAMES[1]).write_bytes(conflict)
        try:select_generation(root,'SYNTHETIC_SELFTEST')
        except ValueError:pass
        else:raise AssertionError('equal revision conflict accepted')
        foreign=generation_encode(b,dict(receipt,device_id='OTHER_DEVICE',gain_sha256='a'*64),2)
        (root/GEN_NAMES[1]).write_bytes(foreign)
        try:select_generation(root,'SYNTHETIC_SELFTEST')
        except ValueError:pass
        else:raise AssertionError('mixed valid device generations accepted')
        (root/GEN_NAMES[1]).write_bytes(new)
        (root/'WRITER.LOCK').touch()
        try:stage_generation(root,path,'SYNTHETIC_SELFTEST',synthetic=True)
        except FileExistsError:pass
        else:raise AssertionError('concurrent writer accepted')
        require((root/GEN_NAMES[0]).read_bytes()==old and (root/GEN_NAMES[1]).read_bytes()==new,'old generations unchanged')
        print('RFCAL_GENERATION_HOST_PASS torn=%d corrupt=%d conflict identity lock' % (len(new),len(new)))
    print("RFCAL_MATRIX_COMPILER_HOST_PASS exact binary format, batch identity, invalid input and staging package")
    return b

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--gain",type=Path);p.add_argument("--noise",type=Path)
    p.add_argument("--native-noise",type=Path)
    p.add_argument("--verify-native-noise",type=Path)
    p.add_argument("--output",type=Path);p.add_argument("--package",type=Path)
    p.add_argument("--verify-package",type=Path);p.add_argument("--device-id")
    p.add_argument("--stage-generation",type=Path);p.add_argument("--staging-dir",type=Path)
    p.add_argument("--prepare-import",type=Path);p.add_argument("--import-dir",type=Path)
    p.add_argument("--selftest",action="store_true")
    p.add_argument("--fixture-output",type=Path)
    a=p.parse_args()
    if a.verify_native_noise:
        require(a.device_id and not any((a.gain,a.noise,a.native_noise,a.output,a.package,a.verify_package,
                a.stage_generation,a.staging_dir,a.prepare_import,a.import_dir,a.selftest,a.fixture_output)),
                "exclusive native verification")
        require(a.device_id!="SYNTHETIC_SELFTEST","synthetic device")
        payload=a.verify_native_noise.read_bytes()
        floors=native_noise_floors(payload)
        print(json.dumps(dict(device_id=a.device_id,rows=len(floors),valid=sum(n!=NA for n in floors.values()),
            sha256=hashlib.sha256(payload).hexdigest(),identity="OPERATOR_PAIRING_REQUIRED")))
        return
    if a.native_noise:
        require(a.device_id and not any((a.noise,a.verify_package,a.stage_generation,a.prepare_import,a.selftest)),
                "native noise requires explicit device pairing and staging mode")
    if a.prepare_import:
        require(a.device_id and a.import_dir and not any((a.gain,a.noise,a.output,a.package,a.verify_package,a.stage_generation,a.staging_dir,a.selftest,a.fixture_output)),"exclusive import preparation mode")
        print("PAIR TOKEN: "+prepare_import(a.import_dir,a.prepare_import,a.device_id))
        print("Copy IMPORT.BIN and IMPORT.OK to /NEPTUN/RF_CAL; verify token and correct receiver locally before IMPORT. Nominal calibration only.")
        return
    require(not a.import_dir,"import directory requires prepare-import")
    if a.selftest:
        require(not any((a.gain,a.noise,a.output,a.package,a.verify_package,a.device_id,a.stage_generation,a.staging_dir)),"selftest mode")
        b=selftest()
        if a.fixture_output:
            require(a.fixture_output.name.endswith(".synthetic.fixture"),"fixture suffix")
            with a.fixture_output.open("xb") as f:f.write(b)
        return
    if a.stage_generation:
        require(a.device_id and a.staging_dir and not any((a.gain,a.noise,a.output,
                a.package,a.verify_package,a.fixture_output)),"exclusive generation staging mode")
        rev=stage_generation(a.staging_dir,a.stage_generation,a.device_id)
        print("STAGING GENERATION %d VERIFIED; NOT AUTHORIZED FOR INSTALLATION" % rev)
        return
    require(not a.staging_dir,"staging directory requires stage-generation")
    if a.verify_package:
        require(a.device_id and not any((a.gain,a.noise,a.output,a.package,a.fixture_output)),
                "read-only package verification requires expected device ID")
        print(json.dumps(verify_package(a.verify_package,a.device_id),indent=2))
        print("STAGING VERIFIED; NOT AUTHORIZED FOR INSTALLATION")
        return
    require(not a.device_id or a.native_noise,"device ID only for package verification or native pairing")
    require(bool(a.output)!=bool(a.package) and not a.fixture_output,"choose one staging output")
    require(not a.output or a.output.name=="CAL_MATRIX.BIN","staging output name")
    require(not a.package or a.package.name=="NEPTUN_CAL_MATRIX_STAGING.zip","staging package name")
    b,receipt=build(a.gain.read_bytes() if a.gain else None,a.noise.read_bytes() if a.noise else None,
        native_noise=a.native_noise.read_bytes() if a.native_noise else None,device_id=a.device_id)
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
