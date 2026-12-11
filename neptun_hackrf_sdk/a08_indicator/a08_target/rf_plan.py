#!/usr/bin/env python3
"""Encode externally MEASURED RF-response records into the existing NRP1
wire format. No measurement is performed by this program. Do not use
synthetic selftest fixtures on hardware. Never writes CAL_A/B or firmware.
"""
import argparse
import hashlib
import json
import pathlib
import struct
import sys

PIN = "5a2d755e436bfb364c1058334e7387ba322cc96a"
MAX_HZ = 7_000_000_000
FIELDS = ("center_hz", "rate_hz", "width_hz", "response_id", "enbw_db10",
          "lna_db", "vga_db", "amp", "dc", "start_hz", "usable_hz", "rf_bandwidth_hz")
def require(condition, message):
    if not condition:
        raise ValueError(message)

def mix(a, b):
    return ((a ^ b) * 16777619) & 0xffffffff

def checksum(data):
    value = 2166136261
    for byte in data:
        value = mix(value, byte)
    return value

def point(values):
    require(set(values) == set(FIELDS), "exact point field inventory")
    require(all(type(values[k]) is int for k in FIELDS), "integer fields only")
    center, rate, width, response, enbw, lna, vga, amp, dc, start, usable, analog = (
        values[k] for k in FIELDS)
    require(rate in (5_000_000, 10_000_000, 20_000_000), "rate")
    require(0 <= start <= MAX_HZ and 0 <= center <= MAX_HZ and start + width <= MAX_HZ, "frequency")
    require(amp in (0, 1) and dc in (0, 1, 2), "amp/DC")
    require(0 <= lna <= 40 and lna % 8 == 0 and 0 <= vga <= 62 and vga % 2 == 0, "gain")
    require(1 <= response <= 0xffffffff and 0 <= enbw <= 900, "measured response/ENBW")
    require((rate + 255)//256 <= width <= (rate//5 if dc == 2 else rate//2), "single slice width")
    require(width <= usable <= rate and analog == 12_000_000, "usable/analog bandwidth")
    logical = start + width//2
    shift = (1 if logical >= rate//8 else -1) if dc == 2 else 0
    require(center == logical - shift*(rate//8), "actual tuned center")
    # Independent 64-bit-coordinate oracle, not a copy of the optimized
    # target bin-selection algorithm. Require >=3 cells on both sides.
    lo = shift*(rate//8) - width//2
    hi = shift*(rate//8) + (width+1)//2
    require(lo >= -(usable//2) and hi <= usable//2, "outside measured usable band")
    cells = [k*rate for k in range(-128,128)
             if abs(k)>2 and 2*(k*rate-rate)>=-usable*256 and 2*(k*rate+rate)<=usable*256]
    require(sum(x<=lo*256-3*rate for x in cells)>=3 and
            sum(x>=hi*256+3*rate for x in cells)>=3, "insufficient side reference cells")
    key = (center,rate,width,response,enbw,lna,vga,amp,dc)
    raw = struct.pack("<QIIIhhBBBBQII",center,rate,width,response,enbw,0,lna,vga,amp,dc,start,usable,analog)
    require(len(raw)==44,"record size")
    return key, raw + struct.pack("<I",checksum(raw))

def encode(points):
    # Conservative host input limit only; target checks actual heap.
    # 1877 is not an assurance that this many points will fit.
    require(type(points) is list and 1 <= len(points) <= 1877, "plan count")
    records=[];keys=set();digest=2166136261
    for values in points:
        key,raw=point(values)
        require(key not in keys,"duplicate exact context")
        keys.add(key);records.append(raw)
        digest=mix(digest,struct.unpack_from("<I",raw,44)[0])
    header=struct.pack("<3sBIIII",b"NRP",1,len(records),digest,0,0)
    return header+struct.pack("<I",checksum(header))+b"".join(records)

def measured(source):
    require(set(source)=={"sdk_commit","board","device_id","measurement_id","points"}, "manifest fields")
    require(source["sdk_commit"]==PIN and source["board"]=="PRALINE", "SDK/board")
    for k in ("device_id","measurement_id"):
        require(isinstance(source[k],str) and bool(source[k].strip()),"missing "+k)
    return encode(source["points"])

def fixture():
    def item(start, rate, width, usable, response, dc):
        center=start+width//2-(rate//8 if dc else 0)
        return dict(zip(FIELDS,(center,rate,width,response,600,16,16,0,dc,start,usable,12_000_000)))
    return [item(99_500_000,20_000_000,1_000_000,12_000_000,1,0),
            item(199_500_000,10_000_000,1_000_000,6_000_000,2,0),
            item(299_750_000,5_000_000,500_000,4_000_000,3,2)]

def selftest():
    rows=fixture()
    raw=encode(rows)
    require(len(raw)==168 and checksum(raw[:20])==struct.unpack_from("<I",raw,20)[0],"header")
    for n in range(3):
        off=24+n*48
        require(checksum(raw[off:off+44])==struct.unpack_from("<I",raw,off+44)[0],"record CRC")
    bad=[[],rows+rows]
    for k,v in (("response_id",0),("center_hz",1),("usable_hz",1_000_000),("rate_hz",1),
                ("lna_db",7),("enbw_db10",901),("rf_bandwidth_hz",1),("amp",True),("dc",3)):
        r=dict(rows[0]);r[k]=v;bad.append([r])
    for r in bad:
        try:encode(r)
        except ValueError:continue
        raise AssertionError("invalid plan accepted")
    print("NEPTUN_RF_PLAN_HOST_SELFTEST_PASS negative_cases="+str(len(bad)))
    return raw

def write_new(path,data):
    with path.open("xb") as f:
        f.write(data)
    require(path.read_bytes()==data,"readback mismatch")

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest",type=pathlib.Path,nargs="?")
    parser.add_argument("output",type=pathlib.Path,nargs="?")
    parser.add_argument("--selftest",action="store_true")
    parser.add_argument("--fixture-output",type=pathlib.Path)
    args=parser.parse_args()
    if args.selftest:
        require(args.manifest is None and args.output is None,"selftest arguments")
        raw=selftest()
        if args.fixture_output:
            require(args.fixture_output.name.endswith(".synthetic.fixture"),"synthetic fixture suffix")
            write_new(args.fixture_output,raw)
        return
    require(args.manifest and args.output and not args.fixture_output,"measured input and output required")
    source=args.manifest.read_bytes()
    manifest=json.loads(source)
    data=measured(manifest)
    require(args.output.name=="PLAN.BIN","output must be PLAN.BIN in operator's staging folder")
    write_new(args.output,data)
    print(json.dumps({"sdk_commit":PIN,"board":"PRALINE","device_id":manifest["device_id"],
        "measurement_id":manifest["measurement_id"],"input_sha256":hashlib.sha256(source).hexdigest(),
        "plan_sha256":hashlib.sha256(data).hexdigest(),"points":len(manifest["points"]),
        "scope":"format/geometry verified; physical measurements not verified by encoder"},indent=2))
if __name__=="__main__":
    try:main()
    except (ValueError,KeyError,TypeError,OSError,struct.error) as exc:
        print("RF PLAN REJECTED:",exc,file=sys.stderr);sys.exit(1)
