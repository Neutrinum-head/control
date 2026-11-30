#!/usr/bin/env python3
"""E4B: compare compiler-derived data ABI; never linked into firmware."""
import hashlib,json,pathlib,re,shlex,struct,subprocess,sys,tempfile
ROOT=pathlib.Path("/havoc")
OUT=pathlib.Path("/evidence")
FIELDS={
"SharedMemory":"application_queue_data app_local_queue_data baseband_message application_queue app_local_queue m4_panic_msg bb_data baseband_ready request_m4_performance_counter m4_performance_counter m4_stack_usage m4_heap_usage m4_buffer_missed radio_tx_drain m4_dma_xfr_count m4_dma_wait_count m4_baseband_loops m4_streaming_marker",
"MessageQueue":"fifo mutex_write",
"FIFO<uint8_t>":"_data _size _in _out",
"Mutex":"m_queue m_owner m_next",
"ToneDef":"delta duration",
"ToneData":"tone_defs silence message",
"Message":"id",
"RSSIStatistics":"accumulator min max count",
"BasebandStatistics":"idle_ticks main_ticks rssi_ticks baseband_ticks saturation",
"ChannelStatistics":"max_db count",
"AudioStatistics":"rms_db max_db count",
"RSSIStatisticsMessage":"id statistics",
"BasebandStatisticsMessage":"id statistics",
"ChannelStatisticsMessage":"id statistics",
"AudioStatisticsMessage":"id statistics",
"ShutdownMessage":"id",
"DisplayFrameSyncMessage":"id",
"UpdateSpectrumMessage":"id",
"RequestSignalMessage":"id signal",
"AudioBeepMessage":"id freq sample_rate duration_ms",
"FIFODataMessage":"id data",
"SpectrumStreamingConfigMessage":"id mode",
"SpecAnConfigMessage":"id shared sampling_rate gen fft_log2n avg_blocks bin_first bins_per_slice slices px_per_bin_num px_per_bin_den window detector",
"SpecAnCapturedMessage":"id gen seq",
"SpecAnSliceMessage":"id gen slice sweep last px_begin px_end",
}
def require(ok,msg):
    if not ok: raise ValueError(msg)
def sha(b): return hashlib.sha256(b).hexdigest()
def items():
    d={}
    for t,fields in FIELDS.items():
        d["sizeof."+t]="sizeof("+t+")"
        d["alignof."+t]="alignof("+t+")"
        for f in fields.split():
            d["offset."+t+"."+f]="__builtin_offsetof("+t+","+f+")"
            d["width."+t+"."+f]="sizeof((("+t+"*)nullptr)->"+f+")"
    for t in ("void*","size_t","bool","Message::ID","RequestSignalMessage::Signal","SpectrumStreamingConfigMessage::Mode","ThreadsQueue"):
        d["sizeof."+t]="sizeof("+t+")"
        d["alignof."+t]="alignof("+t+")"
    d.update({"queue.app_k":"SharedMemory::application_queue_k","queue.local_k":"SharedMemory::app_local_queue_k",
              "message.max":"Message::MAX_SIZE","fifo.record_header":"FIFO<uint8_t>::recsize()",
              "shared.base":"portapack::memory::map::shared_memory.base()","shared.capacity":"portapack::memory::map::shared_memory.size()"})
    header=(ROOT/"firmware/common/message.hpp").read_text()
    m=re.search(r"enum class ID\s*:\s*uint32_t\s*\{(.*?)\};",header,re.S)
    require(m,"message ID enum missing")
    body=re.sub(r"/\*.*?\*/|//[^\n]*","",m.group(1),flags=re.S)
    names=[]
    for token in body.split(","):
        token=token.strip()
        if not token: continue
        hit=re.fullmatch(r"([A-Za-z_]\w*)(?:\s*=\s*\d+)?",token)
        require(hit,"unrecognized enum declaration "+token)
        names.append(hit.group(1))
    require(len(names)==len(set(names)) and names[-1]=="MAX","enum inventory")
    for n in names: d["id."+n]="static_cast<uint32_t>(Message::ID::"+n+")"
    for t,expr in {
        "Shutdown":"ShutdownMessage{}","DisplayFrameSync":"DisplayFrameSyncMessage{}",
        "UpdateSpectrum":"UpdateSpectrumMessage{}","AudioBeep":"AudioBeepMessage{}",
        "RequestSignal":"RequestSignalMessage{RequestSignalMessage::Signal::BeepStopRequest}",
        "SpectrumStreamingConfig":"SpectrumStreamingConfigMessage{SpectrumStreamingConfigMessage::Mode::Stopped}",
        "SpecAnCaptured":"SpecAnCapturedMessage{0,0}","SpecAnSlice":"SpecAnSliceMessage{0,0,0,false,0,0}"
    }.items(): d["ctor."+t]="static_cast<uint32_t>(("+expr+").id)"
    return d
def source(d,core):
    return '#include "portapack_shared_memory.hpp"\n#include "memory_map.hpp"\n#include <cstdint>\n'+\
      '#if !defined(PRALINE) || !defined(LPC43XX_'+core.upper()+')\n#error wrong target\n#endif\n'+\
      'static_assert(__GNUC__==9 && __GNUC_MINOR__==2);\n'+\
      'extern "C" __attribute__((used,section(".neptun_abi"))) const uint32_t neptun_abi[] = {\n'+\
      ',\n'.join('static_cast<uint32_t>('+v+')' for v in d.values())+'\n};\n'
def compile_one(db,core,d):
    target="/firmware/"+("application/event_m0.cpp" if core=="m0" else "baseband/event_m4.cpp")
    rows=[x for x in db if x["file"].endswith(target)]
    require(len(rows)==1,"expected one compile command for "+target+", got "+str(len(rows)))
    row=rows[0];args=row.get("arguments") or shlex.split(row["command"])
    cwd=pathlib.Path(row["directory"])
    src=pathlib.Path(row["file"])
    if not src.is_absolute():src=(cwd/src).resolve()
    require(src.is_file() and ROOT in src.parents,"invalid original source")
    require(sum(x=="-o" for x in args)==1 and args.count("-c")==1,"unexpected compile command")
    require(any(x.startswith("-mcpu=cortex-"+core) for x in args),"wrong target cpu")
    require("arm-none-eabi" in pathlib.Path(args[0]).name,"unexpected compiler")
    obj=OUT/("abi_"+core+".o")
    cpp=source(d,core)
    (OUT/("abi_"+core+".cpp")).write_text(cpp)
    with tempfile.NamedTemporaryFile(mode="w",suffix=".cpp",prefix="neptun_abi_",dir=src.parent) as f:
        f.write(cpp);f.flush()
        matched=[i for i,a in enumerate(args) if not a.startswith("-") and (cwd/pathlib.Path(a)).resolve()==src]
        require(len(matched)==1,"source argument ambiguous")
        args[matched[0]]=f.name
        args[args.index("-o")+1]=str(obj)
        require(not any(x in args for x in ("-MD","-MMD","-MF","-MT","-MQ")),"dependency output flags require explicit review")
        args+=["-fno-access-control","-Wno-invalid-offset","-Wno-invalid-offset-of","-Wno-invalid-offsetof","-fno-lto"]
        # GCC uses -Wno-invalid-offsetof; only that flag is needed.
        args=[x for x in args if x not in ("-Wno-invalid-offset","-Wno-invalid-offset-of")]
        (OUT/("command_"+core+".json")).write_text(json.dumps({"original":row,"probe":args},indent=2)+"\n")
        subprocess.run(args,cwd=cwd,check=True)
    data=obj.read_bytes()
    require(data[:7]==b"\x7fELF\x01\x01\x01" and struct.unpack_from("<HH",data,16)==(1,40),"not ARM relocatable ELF")
    sec=OUT/("abi_"+core+".bin")
    subprocess.run(["arm-none-eabi-objcopy","-O","binary","--only-section=.neptun_abi",str(obj),str(sec)],check=True)
    raw=sec.read_bytes()
    require(len(raw)==len(d)*4,"ABI table length")
    result=dict(zip(d,struct.unpack("<"+"I"*len(d),raw)))
    (OUT/("abi_"+core+".json")).write_text(json.dumps(result,indent=2)+"\n")
    return result
def validate(a,b):
    require(set(a)==set(b),"ABI key set mismatch")
    diff={k:[a[k],b[k]] for k in a if a[k]!=b[k]}
    require(not diff,"ABI mismatch: "+json.dumps(diff,sort_keys=True))
    expected={"sizeof.void*":4,"sizeof.size_t":4,"sizeof.bool":1,"sizeof.Message::ID":4,"sizeof.Message":4,
              "offset.Message.id":0,"message.max":512,"queue.app_k":11,"queue.local_k":11,
              "fifo.record_header":2,"shared.base":0x10090000,"shared.capacity":8192,
              "width.SharedMemory.application_queue_data":2048,"width.SharedMemory.app_local_queue_data":2048,
              "id.Shutdown":5,"id.MAX":125}
    for k,v in expected.items():require(a.get(k)==v,"unexpected baseline "+k)
    require(0<a["sizeof.SharedMemory"]<=8192,"SharedMemory overflow")
    for t,fields in FIELDS.items():
        for f in fields.split():
            require(a["offset."+t+"."+f]+a["width."+t+"."+f]<=a["sizeof."+t],"field outside "+t)
        if t.endswith("Message"):
            require(a["offset."+t+".id"]==0 and a["sizeof."+t]<=512,"message layout "+t)
    for k,v in a.items():
        if k.startswith("ctor."):require(v==a["id."+k[5:]],"constructor ID "+k)
    ids={}
    for k,v in a.items():
        if k.startswith("id."):ids.setdefault(v,[]).append(k[3:])
    aliases={str(k):sorted(v) for k,v in ids.items() if len(v)>1}
    require(aliases=={"58":["BlePacket","FSKRxConfigure"]},"unexpected ID aliases "+str(aliases))
    return aliases
def main():
    OUT.mkdir(exist_ok=True)
    d=items()
    db=json.loads((ROOT/"build/compile_commands.json").read_text())
    a=compile_one(db,"m0",d);b=compile_one(db,"m4",d)
    aliases=validate(a,b)
    # Independently mutate real measured values, not synthetic equality only.
    cases={"offset.SharedMemory.baseband_message":4,"sizeof.MessageQueue":4,"id.Shutdown":1,
           "offset.FIFO<uint8_t>._out":4,"width.SharedMemory.application_queue_data":4,
           "sizeof.SharedMemory":8,"offset.SpecAnCapturedMessage.seq":4}
    for k,delta in cases.items():
        bad=dict(b);bad[k]+=delta
        try:validate(a,bad)
        except ValueError:continue
        raise ValueError("negative fixture accepted "+k)
    bad=dict(b);del bad["id.Shutdown"]
    try:validate(a,bad)
    except ValueError:pass
    else:raise ValueError("missing key accepted")
    # Identical wrong layouts on both cores must still fail baseline invariants.
    for k in ("shared.base","message.max","queue.app_k","id.Shutdown"):
        bad=dict(a);bad[k]+=1
        try:validate(bad,bad)
        except ValueError:continue
        raise ValueError("wrong common baseline accepted "+k)
    result={"status":"E4B_ABI_BASELINE_PASS","fields_compared":len(a),"negative_fixtures":len(cases)+1+4,
            "aliases":aliases,"shared_size":a["sizeof.SharedMemory"],
            "shared_alignment":a["alignof.SharedMemory"],"scope":"selected data layout only; no runtime IPC or candidate release qualification"}
    (OUT/"E4B_report.json").write_text(json.dumps(result,indent=2)+"\n")
    print(json.dumps(result,indent=2))
if __name__=="__main__":
    main()
