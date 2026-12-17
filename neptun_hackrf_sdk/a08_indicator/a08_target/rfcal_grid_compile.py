#!/usr/bin/env python3
"""Independent offline validator for conducted RF-CAL grid evidence.

Output is a NOMINAL transfer draft, not an absolute calibration, NRP1,
NRC1 or a device-installable file. No serial, hardware or SD access.
The source's OFF background is not terminated noise. Center-tone
observations cannot establish usable bandwidth or ENBW.
"""
import argparse
import copy
import hashlib
import json
import math
from pathlib import Path

SDK = "5a2d755e436bfb364c1058334e7387ba322cc96a"
FREQUENCIES = (10, 20, 50, 100, 200, 400, 800)
GAINS = ((0, 0), (0, 32), (8, 0), (16, 0), (16, 16), (32, 0))
ATT = (0, 3, 6, 10, 20, 30, 40)
RESPONSE_CENTERS = (10,20,50,100,200,400,798)
RESPONSE_OFFSETS = (-2000000,-1500000,-1000000,-750000,-625000,-500000,-375000,-250000,-125000,0,125000,250000,375000,500000,625000,750000,1000000,1500000,2000000)
KEYS = ("SourceNominal", "AttDb", "RxNominal", "RawDBFS", "DB10",
        "Epoch", "Transaction", "Coverage", "Rails", "ADCsum", "ADCpeak")

def require(ok, why):
    if not ok:
        raise ValueError(why)

def fields(obj, expected):
    require(type(obj) is dict and set(obj) == set(expected), "field inventory")

def integer(value, lo, hi):
    require(type(value) is int and lo <= value <= hi, "integer bounds")
    return value

def plan(att):
    integer(att, 0, 40)
    require(att in ATT, "unsupported ATT")
    if att == 20:
        return -50, -30
    hi = min(-20, -50 + att)
    return hi - 10, hi

def high_gain_plan(att,lna,vga,amp):
    # Independent context-specific conservative level cap. No inference
    # of physical output, no nominal values below the rated accuracy band.
    require(type(att) is int and att in ATT+(50,60,70,80),"high gain ATT")
    require(type(lna) is int and lna in range(0,41,8)
            and type(vga) is int and vga in range(0,63,2)
            and type(amp) is int and amp in (0,1),"high gain context")
    extra=max(0,lna+vga-32)+20*amp
    hi=(min(-20,-50+att-extra)//5)*5
    return (-70,hi) if hi>=-65 else None

def db10(db):
    # Explicit ties away from zero. No float on device.
    value = math.floor(abs(db)*10 + 0.5)
    return -value if db < 0 else value

def signal(off, on):
    d = on["DB10"] - off["DB10"]
    require(d >= -10, "inconsistent background")
    ratio = math.expm1(math.log(10)*d/100)
    if ratio <= 0:
        return None
    snr = 10*math.log10(ratio)
    return (off["DB10"]/10 + snr, snr)

def sample(row, att, previous, bounds=None):
    fields(row, KEYS)
    require(row["AttDb"] == att and type(row["AttDb"]) is int, "ATT mismatch")
    e = integer(row["Epoch"], 1, (1 << 64)-1)
    require(e > previous, "stale epoch")
    integer(row["Transaction"], 1, (1 << 32)-1)
    require(type(row["Coverage"]) is int and row["Coverage"] == 2056, "coverage")
    require(type(row["Rails"]) is int and row["Rails"] == 0, "rails")
    peak = integer(row["ADCpeak"], 0, 8191)
    integer(row["ADCsum"], 0, 2048*peak)
    raw = integer(row["DB10"], -1200, -150)
    require(type(row["RawDBFS"]) in (int,float)
            and math.isfinite(row["RawDBFS"])
            and abs(row["RawDBFS"] - raw/10) < 1e-8, "DB10 mismatch")
    label = row["SourceNominal"]
    require(type(label) is str, "source label")
    if label == "OFF":
        require(row["RxNominal"] is None, "OFF input level")
    else:
        lo, hi = plan(att) if bounds is None else bounds
        require(label in [str(x) for x in range(lo, hi+1, 5)], "source level")
        require(type(row["RxNominal"]) is int and row["RxNominal"] == int(label)-att,
                "nominal input mismatch")
    return e

def pair(off, a, b):
    x, y = signal(off, a), signal(off, b)
    require(x is not None and y is not None and min(x[1],y[1]) >= 10, "SNR")
    step = int(b["SourceNominal"])-int(a["SourceNominal"])
    require(5 <= step <= 10 and abs(y[0]-x[0]-step) <= 2, "relative slope")
    return x, y

def compile_responses(responses, att, previous):
    require(type(responses) is list and len(responses) == len(RESPONSE_CENTERS), "response inventory")
    strong = str(plan(att)[1])
    result = []
    for ctx, center in zip(responses, RESPONSE_CENTERS):
        fields(ctx, ("MHz","Lna","Vga","OffBefore","Points","CenterRepeat","OffAfter"))
        require(all(type(ctx[k]) is int for k in ("MHz","Lna","Vga"))
                and (ctx["MHz"],ctx["Lna"],ctx["Vga"]) == (center,16,16), "response context")
        before, after, repeat = ctx["OffBefore"],ctx["OffAfter"],ctx["CenterRepeat"]
        points = ctx["Points"]
        require(type(points) is list and len(points) == len(RESPONSE_OFFSETS), "response offsets")
        previous = sample(before, att, previous)
        require(before["SourceNominal"] == "OFF", "response initial OFF")
        for p, off in zip(points, RESPONSE_OFFSETS):
            fields(p, ("OffsetHz","Observation"))
            require(type(p["OffsetHz"]) is int and p["OffsetHz"] == off, "response offset order")
            previous = sample(p["Observation"], att, previous)
            require(p["Observation"]["SourceNominal"] == strong, "response fixed source level")
        previous = sample(repeat, att, previous)
        previous = sample(after, att, previous)
        require(repeat["SourceNominal"] == strong and after["SourceNominal"] == "OFF", "response brackets")
        require(abs(before["DB10"]-after["DB10"]) <= 10, "response background drift")
        # Average bracket powers, not logarithms. Estimates below 10 dB
        # SNR are censored, not zero-valued measurements or certified bounds.
        n = (10**(before["DB10"]/100)+10**(after["DB10"]/100))/2
        def estimate(r):
            ratio = 10**(r["DB10"]/100)/n-1
            if ratio < 10:
                return None
            return 10*math.log10(n*ratio)
        ref = estimate(points[RESPONSE_OFFSETS.index(0)]["Observation"])
        check = estimate(repeat)
        stable = ref is not None and check is not None and abs(ref-check) <= 1
        relative = []
        for p in points:
            value = estimate(p["Observation"])
            relative.append(None if not stable or value is None else value-ref)
        # Partial trapezoidal integral of RESOLVED adjacent samples only.
        # Never infer missing tails, analog usable bandwidth or total ENBW.
        integral, span = 0.0,0
        for a,b,x,y in zip(RESPONSE_OFFSETS,RESPONSE_OFFSETS[1:],relative,relative[1:]):
            if x is not None and y is not None:
                integral += (b-a)*(10**(x/10)+10**(y/10))/2
                span += b-a
        result.append(dict(frequency_hz=center*1000000,lna_db=16,vga_db=16,
                           center_stable=stable,offset_hz=list(RESPONSE_OFFSETS),
                           relative_db10=[None if x is None else db10(x) for x in relative],
                           resolved_span_hz=span,partial_integral_hz=round(integral) if span else None,
                           total_enbw_qualified=False))
    return result

def compile_context_observations(ctx, att, previous, bounds=None):
    """Shared validation of bounded nominal source sweeps."""
    lo, hi = plan(att) if bounds is None else bounds
    require(type(ctx["Qualified"]) is bool, "qualification type")
    rows = ctx["Observations"]
    require(type(rows) is list and 3 <= len(rows) <= (hi-lo)//5+3, "sample count")
    for row in rows:
        previous = sample(row, att, previous, bounds)
    require(rows[0]["SourceNominal"] == rows[-1]["SourceNominal"] == "OFF", "OFF brackets")
    require(abs(rows[-1]["DB10"]-rows[0]["DB10"]) <= 10, "background drift")
    levels = [int(r["SourceNominal"]) for r in rows[1:-1]]
    require(levels == list(range(lo,lo+5*len(levels),5)), "adaptive source order")
    qualifying = []
    for index,r in enumerate(rows[1:-1]):
        s = signal(rows[0],r)
        if s is not None and s[1] >= 10:
            qualifying.append(index+1)
        elif qualifying:
            raise ValueError("SNR fell as source increased")
    is_pair = len(qualifying) == 2
    require(len(qualifying) <= 2 and ctx["Qualified"] == is_pair, "qualification mismatch")
    result = dict(status="RELATIVE_PAIR" if is_pair else "INSUFFICIENT_SNR",
                  off_before_db10=rows[0]["DB10"],off_after_db10=rows[-1]["DB10"])
    if is_pair:
        require(qualifying[-1] == len(rows)-2, "unexpected capture after pair")
        a,b = [rows[i] for i in qualifying]
        points = [pair(off,a,b) for off in (rows[0],rows[-1])]
        offsets = [row["RxNominal"]-estimate[0]
                   for pair_points in points for row,estimate in zip((a,b),pair_points)]
        result.update(nominal_offset_db10=db10(sum(offsets)/len(offsets)),
                      offset_spread_db10=db10(max(offsets)-min(offsets)),
                      minimum_snr_db10=db10(min(p[1] for pp in points for p in pp)))
    else:
        require(levels[-1] == hi, "incomplete unqualified context")
    return result, previous

def compile_evidence(doc):
    keys = ("Schema","DeviceId","Board","SDK","Generator","AttDb","RateHz",
            "WidthHz","Amp","Dc","EndAck","OffAck","Contexts")
    extended = doc.get("Schema") == "NEPTUN_GRID_RAW_2"
    fields(doc, keys+("Responses",) if extended else keys)
    require(doc["Schema"] in ("NEPTUN_GRID_RAW_1","NEPTUN_GRID_RAW_2") and doc["Board"] == "PRALINE"
            and doc["SDK"] == SDK and doc["Generator"] == "tinySA4_v1.4-354-gd17726a", "identity")
    require(type(doc["DeviceId"]) is str and bool(doc["DeviceId"].strip()), "device ID")
    require(doc["EndAck"] is True and doc["OffAck"] is True, "session completion")
    for k,v in (("RateHz",20000000),("WidthHz",1000000),("Amp",0),("Dc",2)):
        require(type(doc[k]) is int and doc[k] == v, "RF geometry")
    att = doc["AttDb"]
    lo, hi = plan(att)
    expected = [(f,l,v) for f in FREQUENCIES for l,v in GAINS]
    contexts = doc["Contexts"]
    require(type(contexts) is list and len(contexts) == len(expected), "context inventory")
    previous = 0
    results = []
    for ctx, key in zip(contexts, expected):
        fields(ctx, ("MHz","Lna","Vga","Qualified","Observations"))
        require(all(type(ctx[k]) is int for k in ("MHz","Lna","Vga"))
                and (ctx["MHz"],ctx["Lna"],ctx["Vga"]) == key, "context order/identity")
        result, previous = compile_context_observations(ctx, att, previous)
        result = dict(frequency_hz=key[0]*1000000,lna_db=key[1],vga_db=key[2],**result)
        results.append(result)
    responses = compile_responses(doc["Responses"],att,previous) if extended else []
    qualified = [r for r in results if r["status"] == "RELATIVE_PAIR"]
    # Frequency refinement proposals only. No interpolation is certified
    # without measurements at the proposed intermediate points.
    lookup = {(r["frequency_hz"],r["lna_db"],r["vga_db"]):r for r in qualified}
    midpoints = []
    transfers = []
    for l,v in GAINS:
        for a,b in zip(FREQUENCIES,FREQUENCIES[1:]):
            x,y = lookup.get((a*1000000,l,v)),lookup.get((b*1000000,l,v))
            if x and y:
                midpoints.append(dict(frequency_hz=((a+b)//2)*1000000,lna_db=l,vga_db=v,
                    endpoint_delta_db10=abs(x["nominal_offset_db10"]-y["nominal_offset_db10"])))
    for f in FREQUENCIES:
        ref = lookup.get((f*1000000,16,16))
        if not ref:
            continue
        for l,v in GAINS:
            x = lookup.get((f*1000000,l,v))
            if x and (l,v)!=(16,16):
                transfers.append(dict(frequency_hz=f*1000000,lna_db=l,vga_db=v,
                    nominal_delta_db10=ref["nominal_offset_db10"]-x["nominal_offset_db10"]))
    midpoints.sort(key=lambda x:(-x["endpoint_delta_db10"],x["frequency_hz"],x["lna_db"],x["vga_db"]))
    return dict(schema="NEPTUN_NOMINAL_RESPONSE_DRAFT_1",device_id=doc["DeviceId"],sdk=SDK,
                att_db_nominal=att,qualified_contexts=len(qualified),total_contexts=len(results),
                physical_calibration_qualified=False,production_installable=False,
                reference_plane="source nominal minus nominal external ATT; cable and source uncertainty unverified",
                enbw_measured=False,terminated_noise_measured=False,
                contexts=results,nominal_gain_transfers=transfers,proposed_midpoint_checks=midpoints,
                selected_band_response_drafts=responses)

def compile_terminated(doc, device_id):
    fields(doc, ("Schema","DeviceId","Board","SDK","RateHz","WidthHz","Amp","Dc",
                 "TerminationConfirmed","EndAck","Contexts"))
    require(doc["Schema"]=="NEPTUN_TERMINATED_RAW_1" and doc["DeviceId"]==device_id
            and doc["Board"]=="PRALINE" and doc["SDK"]==SDK,"terminated identity")
    require(doc["TerminationConfirmed"] is True and doc["EndAck"] is True,"termination/END")
    for k,v in (("RateHz",20000000),("WidthHz",1000000),("Amp",0),("Dc",2)):
        require(type(doc[k]) is int and doc[k]==v,"terminated geometry")
    expected=[(f,l,v) for f in FREQUENCIES for l,v in GAINS]
    contexts=doc["Contexts"]
    require(type(contexts) is list and len(contexts)==len(expected),"terminated context inventory")
    result=[];previous=0
    for ctx,key in zip(contexts,expected):
        fields(ctx,("MHz","Lna","Vga","Stable","Observations"))
        require(all(type(ctx[k]) is int for k in ("MHz","Lna","Vga"))
                and (ctx["MHz"],ctx["Lna"],ctx["Vga"])==key,"terminated context")
        rows=ctx["Observations"]
        require(type(rows) is list and len(rows)==32,"terminated count")
        for row in rows:
            previous=sample(row,0,previous)
            require(row["SourceNominal"]=="OFF","terminated source must be absent")
        levels=sorted(row["DB10"] for row in rows)
        spread=levels[-1]-levels[0]
        stable=spread<=30
        require(type(ctx["Stable"]) is bool and ctx["Stable"]==stable,"terminated stability mismatch")
        result.append(dict(frequency_hz=key[0]*1000000,lna_db=key[1],vga_db=key[2],
            stable=stable,integrated_floor_db10=math.trunc((levels[15]+levels[16])/2) if stable else None,
            spread_db10=spread,samples=32))
    return result

def attach_terminated(draft, noise):
    references=compile_terminated(noise,draft["device_id"])
    for r,n in zip(draft["contexts"],references):
        require(all(r[k]==n[k] for k in ("frequency_hz","lna_db","vga_db")),"draft/termination context")
        # Difference of two integrated dBFS levels, exact same geometry.
        # Not signal-only SNR, not absolute input-referred noise or PSD.
        floor=n["integrated_floor_db10"]
        r["terminated_integrated_floor_db10"]=floor
        r["terminated_spread_db10"]=n["spread_db10"]
        r["source_off_excess_db10"]=None if floor is None else math.trunc(
            (r["off_before_db10"]+r["off_after_db10"])/2)-floor
    draft["terminated_reference_contexts"]=sum(n["stable"] for n in references)
    draft["terminated_integrated_reference_measured"]=True
    draft["termination_is_operator_confirmed"]=True
    # Keep existing noise-density admission false.
    return draft

def practical_matrix(draft):
    """Independent amplitude/noise table. No ENBW or NRP1 prerequisite.
    Offset is input nominal dBm minus noise-subtracted tone dBFS.
    Use on the same normalized power metric and RF/DSP geometry only.
    Noise is the terminated integrated reference, not noise density.
    """
    rows=[]
    for r in draft["contexts"]:
        k=r.get("nominal_offset_db10") if r["status"]=="RELATIVE_PAIR" else None
        floor=r.get("terminated_integrated_floor_db10")
        rows.append(dict(frequency_hz=r["frequency_hz"],lna_db=r["lna_db"],vga_db=r["vga_db"],
                         amp=0,correction_db10=k,noise_dbfs_db10=floor,
                         noise_equivalent_dbm_db10=None if floor is None or k is None else floor+k,
                         correction_spread_db10=r.get("offset_spread_db10"),
                         noise_spread_db10=r.get("terminated_spread_db10")))
    return dict(schema="NEPTUN_PRACTICAL_MATRIX_1",device_id=draft["device_id"],sdk=draft["sdk"],
                scope="nominal source reference, measured points only; not a metrological calibration",
                rate_hz=20000000,width_hz=1000000,dc=2,rf_bandwidth_hz=12000000,
                power_metric="selected_band_integrated_dbfs",
                offset_definition="nominal_input_dbm_minus_signal_dbfs",
                units="signed tenths of dB; null means unavailable",
                nominal_att_db=draft["att_db_nominal"],
                matrix_rows=rows,
                physical_calibration_qualified=False,
                target_installable=False)

def fixture():
    # Synthetic fixture stays in memory and is never exportable.
    rows=[]
    e=0
    for f in FREQUENCIES:
        for l,v in GAINS:
            obs=[]
            # two valid relative points; different source gain states are
            # deliberately not modelled in this codec/validation test.
            for label,raw in (("OFF",-589),("-60",-472),("-55",-422),("OFF",-589)):
                e+=1
                obs.append(dict(SourceNominal=label,AttDb=0,
                    RxNominal=None if label=="OFF" else int(label),RawDBFS=raw/10,DB10=raw,
                    Epoch=e,Transaction=1,Coverage=2056,Rails=0,ADCsum=882,ADCpeak=13))
            rows.append(dict(MHz=f,Lna=l,Vga=v,Qualified=True,Observations=obs))
    return dict(Schema="NEPTUN_GRID_RAW_1",DeviceId="SYNTHETIC_SELFTEST",Board="PRALINE",SDK=SDK,
                Generator="tinySA4_v1.4-354-gd17726a",AttDb=0,RateHz=20000000,WidthHz=1000000,
                Amp=0,Dc=2,EndAck=True,OffAck=True,Contexts=rows)

def selftest():
    doc=fixture()
    out=compile_evidence(doc)
    require(out["qualified_contexts"]==42 and len(out["proposed_midpoint_checks"])==36
            and len(out["nominal_gain_transfers"])==35 and not out["production_installable"],"fixture")
    # Actual #711 arithmetic vector; no claim of additional hardware measurements.
    x,y=pair(dict(DB10=-589),dict(DB10=-472,SourceNominal="-60"),dict(DB10=-372,SourceNominal="-50"))
    require(abs(y[0]-x[0]-10.274554384434085)<1e-10,"actual arithmetic vector")
    def invalid(change):
        d=copy.deepcopy(doc)
        change(d)
        try:
            compile_evidence(d)
        except (ValueError,TypeError,KeyError):
            return
        raise AssertionError("invalid evidence accepted")
    for key,value in (("Epoch",1),("Coverage",2055),("Rails",1),("ADCpeak",8192),
                      ("ADCsum",100000),("DB10",-32768),("RawDBFS",0),("RxNominal",-20),
                      ("SourceNominal","-45")):
        invalid(lambda d,k=key,v=value:d["Contexts"][0]["Observations"][1].update({k:v}))
    invalid(lambda d:d.update(OffAck=False))
    invalid(lambda d:d["Contexts"].pop())
    invalid(lambda d:d["Contexts"][1].update(Vga=0))
    invalid(lambda d:d["Contexts"][0].update(Qualified=False))
    invalid(lambda d:d["Contexts"][0]["Observations"][-1].update(DB10=-570,RawDBFS=-57.0))
    # Explicit exhausted SNR context must remain unavailable.
    d=copy.deepcopy(doc)
    first=d["Contexts"][0]
    first["Qualified"]=False
    first["Observations"][1].update(DB10=-580,RawDBFS=-58.0)
    first["Observations"][2].update(DB10=-570,RawDBFS=-57.0)
    first["Observations"].insert(3,dict(first["Observations"][2],SourceNominal="-50",RxNominal=-50,Epoch=4))
    for i,r in enumerate([r for c in d["Contexts"] for r in c["Observations"]],1):
        r["Epoch"]=i
    require(compile_evidence(d)["qualified_contexts"]==41,"incomplete coverage status")
    print("RFCAL_GRID_COMPILER_HOST_PASS 42 contexts, 14 rejection cases, explicit incomplete coverage")
    # Synthetic response fixture: stable center, censored tails. Known
    # 500 kHz rectangular resolved interval for independent integral check.
    d=copy.deepcopy(doc)
    d["Schema"]="NEPTUN_GRID_RAW_2"; d["Responses"]=[]
    e=d["Contexts"][-1]["Observations"][-1]["Epoch"]
    def raw(label, code):
        nonlocal e
        e+=1
        return dict(SourceNominal=label,AttDb=0,RxNominal=None if label=="OFF" else int(label),
                    RawDBFS=code/10,DB10=code,Epoch=e,Transaction=1,Coverage=2056,Rails=0,ADCsum=882,ADCpeak=13)
    for center in RESPONSE_CENTERS:
        before=raw("OFF",-589)
        points=[dict(OffsetHz=x,Observation=raw("-50",-372 if abs(x)<=250000 else -589)) for x in RESPONSE_OFFSETS]
        d["Responses"].append(dict(MHz=center,Lna=16,Vga=16,OffBefore=before,Points=points,
                                   CenterRepeat=raw("-50",-372),OffAfter=raw("OFF",-589)))
    result=compile_evidence(d)["selected_band_response_drafts"]
    require(len(result)==7 and all(r["partial_integral_hz"]==500000
            and r["resolved_span_hz"]==500000 and not r["total_enbw_qualified"]
            and r["relative_db10"][0] is None for r in result),"partial response fixture")
    d["Responses"][0]["Points"][0]["OffsetHz"]+=1
    try:
        compile_evidence(d)
    except ValueError:
        pass
    else:
        raise AssertionError("response offset corruption accepted")
    print("RFCAL_RESPONSE_HOST_PASS 7 response contexts, censored tails, partial integral, offset rejection")
    # Isolated terminated fixture. No synthetic data are written to disk.
    noise=dict(Schema="NEPTUN_TERMINATED_RAW_1",DeviceId=doc["DeviceId"],Board="PRALINE",SDK=SDK,
               RateHz=20000000,WidthHz=1000000,Amp=0,Dc=2,TerminationConfirmed=True,EndAck=True,Contexts=[])
    e=0
    for f in FREQUENCIES:
        for l,v in GAINS:
            obs=[]
            for i in range(32):
                obs.append(raw("OFF",-600+i%11))
            noise["Contexts"].append(dict(MHz=f,Lna=l,Vga=v,Stable=True,Observations=obs))
    joined=attach_terminated(compile_evidence(doc),noise)
    require(joined["terminated_reference_contexts"]==42 and
            joined["contexts"][0]["terminated_integrated_floor_db10"]==-595 and
            joined["contexts"][0]["source_off_excess_db10"]==6 and
            not joined["production_installable"],"terminated join")
    for change in (
        lambda x:x.update(DeviceId="WRONG"),
        lambda x:x.update(TerminationConfirmed=False),
        lambda x:x["Contexts"][0]["Observations"].pop(),
        lambda x:x["Contexts"][0].update(Stable=False),
        lambda x:x["Contexts"][0]["Observations"][1].update(Epoch=1)):
        bad=copy.deepcopy(noise);change(bad)
        try:
            attach_terminated(compile_evidence(doc),bad)
        except ValueError:
            pass
        else:
            raise AssertionError("invalid terminated evidence accepted")
    print("RFCAL_TERMINATED_HOST_PASS 1344 observations, exact context join, five rejection cases")
    m=practical_matrix(joined)
    require(len(m["matrix_rows"])==42 and not m["target_installable"],"matrix scope")
    first=m["matrix_rows"][0]
    require(first["correction_db10"] is not None and first["noise_dbfs_db10"]==-595
            and first["noise_equivalent_dbm_db10"]==first["correction_db10"]-595,"independent matrix values")
    # An unavailable amplitude correction must not erase a valid noise reference.
    missing=copy.deepcopy(joined)
    missing["contexts"][0]["status"]="INSUFFICIENT_SNR"
    row=practical_matrix(missing)["matrix_rows"][0]
    require(row["correction_db10"] is None and row["noise_dbfs_db10"]==-595
            and row["noise_equivalent_dbm_db10"] is None,"independent noise availability")
    # No terminated file is also legitimate for a nominal amplitude-only matrix.
    row=practical_matrix(compile_evidence(doc))["matrix_rows"][0]
    require(row["correction_db10"] is not None and row["noise_dbfs_db10"] is None,"independent amplitude")
    print("RFCAL_PRACTICAL_MATRIX_HOST_PASS independent offset and noise, no ENBW dependency")

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("evidence",type=Path,nargs="?")
    p.add_argument("output",type=Path,nargs="?")
    p.add_argument("--selftest",action="store_true")
    p.add_argument("--terminated",type=Path)
    args=p.parse_args()
    if args.selftest:
        require(args.evidence is None and args.output is None and args.terminated is None,"selftest does not write")
        selftest()
        return
    require(args.evidence and args.output and args.output.name in ("DRAFT_RESPONSE.json","CAL_MATRIX.json"),"draft or practical matrix output only")
    raw=args.evidence.read_bytes()
    source=json.loads(raw)
    require(source.get("DeviceId")!="SYNTHETIC_SELFTEST","synthetic evidence")
    draft=compile_evidence(source)
    draft["evidence_sha256"]=hashlib.sha256(raw).hexdigest()
    if args.terminated:
        raw_noise=args.terminated.read_bytes()
        attach_terminated(draft,json.loads(raw_noise))
        draft["terminated_evidence_sha256"]=hashlib.sha256(raw_noise).hexdigest()
    output=draft
    if args.output.name=="CAL_MATRIX.json":
        output=practical_matrix(draft)
        output["evidence_sha256"]=draft["evidence_sha256"]
        if args.terminated:
            output["terminated_evidence_sha256"]=draft["terminated_evidence_sha256"]
    data=(json.dumps(output,indent=2,allow_nan=False)+"\n").encode("utf-8")
    with args.output.open("xb") as f:
        f.write(data)
    require(args.output.read_bytes()==data,"readback")
    print("DRAFT ONLY: physical calibration NOT QUALIFIED")

if __name__=="__main__":
    main()
