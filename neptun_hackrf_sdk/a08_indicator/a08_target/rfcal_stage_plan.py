#!/usr/bin/env python3
"""Offline admission and staging of externally measured NRP1 response plans.

Does NOT infer ENBW/usable bandwidth from the narrow response draft.
Does NOT perform device calibration, write CAL_A/B, or install an SD file.
An externally measured response manifest is necessary; the validator
checks provenance fields and exact geometry, not physical truth.
"""
import argparse
import copy
import hashlib
import json
from pathlib import Path
import struct
import zipfile

import rfcal_grid_compile as grid
import rf_plan as wire

def require(ok, why):
    if not ok:
        raise ValueError(why)

def stage_inputs(raw_grid, raw_noise, raw_response):
    source=json.loads(raw_grid)
    noise=json.loads(raw_noise)
    measured=json.loads(raw_response)
    require(source["Schema"]=="NEPTUN_GRID_RAW_2","full response sweep evidence required")
    require(source["DeviceId"]!="SYNTHETIC_SELFTEST","synthetic evidence")
    draft=grid.attach_terminated(grid.compile_evidence(source),noise)
    require(draft["qualified_contexts"]==draft["total_contexts"],"incomplete amplitude grid")
    require(draft["terminated_reference_contexts"]==draft["total_contexts"],"incomplete terminated grid")
    require(len(draft["selected_band_response_drafts"])==len(grid.RESPONSE_CENTERS)
            and all(r["center_stable"] for r in draft["selected_band_response_drafts"]),
            "unstable selected-band response")
    require(type(measured) is dict and set(measured)=={"sdk_commit","board","device_id","measurement_id","points"},
            "external measured-plan manifest inventory")
    require(measured["device_id"]==draft["device_id"],"external measurement device mismatch")
    # Existing NRP1 encoder verifies measured response/ENBW fields and
    # actual geometry. This is the sole binary encoding implementation.
    payload=wire.measured(measured)
    points=measured["points"]
    require(len(points)==draft["total_contexts"],"external plan coverage mismatch")
    for p,r in zip(points,draft["contexts"]):
        hz=r["frequency_hz"]
        expected=dict(center_hz=hz-2500000,rate_hz=20000000,width_hz=1000000,
                      lna_db=r["lna_db"],vga_db=r["vga_db"],amp=0,dc=2,
                      start_hz=hz-500000,rf_bandwidth_hz=12000000)
        require(all(p[k]==v for k,v in expected.items()),"external plan exact ordered RF context mismatch")
    # A response identity binds the externally measured geometry, rather
    # than allowing one ID to describe two distinct response definitions.
    identities={}
    for p in points:
        key=p["response_id"]
        geometry=tuple(p[k] for k in wire.FIELDS if k!="response_id")
        require(key not in identities or identities[key]==geometry,"ambiguous response identity")
        identities[key]=geometry
    hashes={name:hashlib.sha256(data).hexdigest() for name,data in (
        ("grid_evidence",raw_grid),("terminated_evidence",raw_noise),("external_measured_response",raw_response),
        ("PLAN.BIN",payload))}
    receipt=dict(schema="NEPTUN_NRP1_STAGE_1",device_id=draft["device_id"],sdk=wire.PIN,
                 measurement_id=measured["measurement_id"],points=len(points),sha256=hashes,
                 scope="externally supplied measured response plan; format and exact context checks only",
                 physical_calibration_qualified=False,production_installable=False,
                 requires_native_terminated_density_calibration=True,
                 requires_owner_and_hardware_admission=True)
    # Do not relabel the draft or claim its partial response integral is ENBW.
    return payload,receipt

def write_stage(output,payload,receipt):
    require(output.name=="NEPTUN_NRP1_STAGING.zip","staging archive name required")
    contents={"PLAN.BIN":payload,"STAGING.json":(json.dumps(receipt,indent=2)+"\n").encode("utf-8")}
    # Exclusive create; no modification of any existing file or device.
    with zipfile.ZipFile(output,"x",compression=zipfile.ZIP_DEFLATED) as z:
        for name,data in contents.items():
            z.writestr(name,data)
    with zipfile.ZipFile(output) as z:
        require(z.testzip() is None and set(z.namelist())==set(contents),"archive inventory/CRC")
        require(all(z.read(name)==data for name,data in contents.items()),"staging readback")

def selftest():
    # Reuse existing synthetic fixtures only in memory. Stage admission
    # must reject the synthetic device before attempting any export.
    d=grid.fixture()
    try:
        stage_inputs(json.dumps(d).encode(),b"{}",b"{}")
    except ValueError:
        pass
    else:
        raise AssertionError("incomplete grid staged")
    d["Schema"]="NEPTUN_GRID_RAW_2"
    try:
        stage_inputs(json.dumps(d).encode(),b"{}",b"{}")
    except ValueError as e:
        require("synthetic evidence" in str(e),"synthetic guard order")
    else:
        raise AssertionError("synthetic grid staged")
    # Isolated codec sanity check uses the existing fixture generator and
    # the real wire encoder; no synthetic file is created.
    payload=wire.encode(wire.fixture())
    require(len(payload)==24+3*48 and struct.unpack_from("<I",payload,4)[0]==3,"NRP1 layout")
    print("RFCAL_NRP1_STAGE_HOST_PASS incomplete/synthetic admission rejected; existing wire codec reused")

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--grid",type=Path)
    p.add_argument("--terminated",type=Path)
    p.add_argument("--measured-response",type=Path)
    p.add_argument("--output",type=Path)
    p.add_argument("--selftest",action="store_true")
    a=p.parse_args()
    if a.selftest:
        require(not any((a.grid,a.terminated,a.measured_response,a.output)),"selftest has no output")
        selftest()
        return
    require(all((a.grid,a.terminated,a.measured_response,a.output)),"all three evidence inputs and staging output required")
    payload,receipt=stage_inputs(a.grid.read_bytes(),a.terminated.read_bytes(),a.measured_response.read_bytes())
    write_stage(a.output,payload,receipt)
    print("STAGING ONLY: physical calibration and hardware admission NOT QUALIFIED")

if __name__=="__main__":
    main()
