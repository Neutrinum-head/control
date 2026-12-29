#!/usr/bin/env python3
"""Replay the actual finite TX path against a simulated locked DMA and audio FIFO."""
from pathlib import Path
import hashlib, subprocess, tempfile
t=Path(__file__).resolve().parent
root=t.parents[2]
def original(commit,path):
    return subprocess.check_output(["git","show",commit+":"+path],cwd=root)
samples=original("60def1ef0924af1e7cf29e2e2de6ff62baaddb12","neptun_hackrf_sdk/core_02b/audio_samples.hpp")
assert hashlib.sha256(samples).hexdigest()=="fd513fbecf0ca86b4e3d479d69608474f66a89e996038d536ac1e49aaf0fc6c5"
core=original("8ef295ce422ba1d7eed1572024042e575396b7f6","neptun_hackrf_sdk/core_02b/audio_service.hpp").decode()
src=(t/"pcm_native_output.hpp").read_text()
before=original("b2eb1962637c520d318b11aab15af7dabd14b9b3",(t/"pcm_native_output.hpp").relative_to(root).as_posix()).decode()
tail=src[src.index("inline ToneStatus play_tone"):]
tail=tail.replace(",Prepare prepare={}","").replace("transfer_prepared(samples,prepare)","transfer_prepared(samples)")
assert tail==before[before.index("inline ToneStatus play_tone"):]
assert src.count("reinterpret_cast<uint32_t>")==2
# Only pointer width and the ARM barriers change on the 64-bit host.
def adapt(s):
    return s.replace("reinterpret_cast<uint32_t>","reinterpret_cast<uintptr_t>").replace('asm volatile("dmb"','asm volatile(""').replace('asm volatile("dsb"','asm volatile(""')
test=r"""
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "audio_samples.hpp"
#include "rx_cycle.hpp"
#define MS2ST(x) (uint32_t(x))
struct Semaphore {int pending{};};
struct Status {uint32_t STATE{},TXFIFO{},INTERRSTAT{};} device;
auto* LPC_I2S0=&device;
auto* LPC_GPDMA=&device;
using Callback=void(*)();
static uint32_t now,now0,terminal,drained,stopped,detect,limit;
static bool locked,active,stayBusy,fifoStuck,immediate;
static unsigned pattern,signals,sleeps,starts,clearCount,waits,transferCount;
static Callback tcHandler,errorHandler;
static void chSysLock(){assert(!locked);locked=true;}
static void chSysUnlock(){assert(locked);locked=false;}
static uint32_t chTimeNow(){return now0+now/1000;}
static void update(){
    if(!fifoStuck&&now>=drained)device.STATE=0;
    if(!stayBusy&&now>=stopped)active=false;
}
static void interrupt(){
    assert(locked&&tcHandler&&errorHandler);
    if(pattern&1)tcHandler();
    if(pattern&2)errorHandler();
    if(pattern&4)tcHandler();
    if(pattern&8)errorHandler();
    if(pattern&16)device.INTERRSTAT=4;
}
static void advance(uint32_t at){
    assert(!locked&&at>=now&&at<100000);
    if(now<terminal&&terminal<=at&&tcHandler){
        now=terminal;chSysLock();interrupt();chSysUnlock();
    }
    now=at;update();
}
static void chThdSleepMilliseconds(unsigned ms){
    assert(ms==1&&!locked);++sleeps;advance((now/1000+1)*1000);
}
void chSemInit(Semaphore* sem,int value){
    assert(locked&&value==0);sem->pending=0;
}
void chSemSignalI(Semaphore* sem){
    assert(locked&&sem->pending==0);++signals;++sem->pending;
}
int chSemWaitTimeoutS(Semaphore* sem,uint32_t ms){
    assert(locked&&ms>0&&ms<=30);++waits;
    limit=(now/1000+ms)*1000;
    chSysUnlock();
    if(!sem->pending&&terminal>now&&terminal<limit)advance(terminal);
    if(!sem->pending)advance(limit);
    chSysLock();
    if(!sem->pending)return -1;
    --sem->pending;return 0;
}
int chSemWaitTimeout(Semaphore* sem,uint32_t ms){
    chSysLock();int result=chSemWaitTimeoutS(sem,ms);chSysUnlock();return result;
}
namespace neptun_audio {
namespace hw {
enum class FlowControl {MemoryToPeripheral_DMAControl};
namespace channel {
struct Control{unsigned count,v[12];};
struct Config{unsigned a,b,c;FlowControl flow;unsigned v[5];};
struct LLI{uintptr_t src,dst,next;Control ctl;};
}
}
struct Channel {
    void configure(const hw::channel::LLI& d,hw::channel::Config c){
        assert(locked&&!active&&d.dst==uintptr_t(&device.TXFIFO)&&!d.next);
        assert(c.b==10&&c.c==10);
        transferCount=d.ctl.count;
    }
    void set_handlers(Callback a,Callback b){
        assert(locked&&!active);tcHandler=a;errorHandler=b;
    }
    void enable(){
        assert(locked&&!active&&tcHandler&&errorHandler);active=true;++starts;
        device.STATE=1u<<16;
        if(immediate)interrupt();
    }
    void disable(){assert(locked);detect=now;update();}
    void clear_interrupts(){assert(locked&&!active);++clearCount;device.INTERRSTAT=0;}
} channel;
constexpr size_t tx=2;
bool inactive(){return !active;}
#include "flags.inc"
}
#include "prior.hpp"
#include "output.hpp"
using namespace neptun_audio;
static void reset(unsigned initial=0){
    assert(!locked);
    now=initial;now0=UINT32_MAX-8;terminal=initial+9800;drained=initial+10000;stopped=0;detect=0;
    pattern=1;signals=sleeps=starts=clearCount=waits=transferCount=0;
    tcHandler=errorHandler=nullptr;device={};active=stayBusy=fifoStuck=immediate=false;
    sticky_fault=false;
}
static void verify(bool ok){
    assert(!locked&&starts==1&&waits==1&&signals<=1);
    assert(ok==!sticky_fault);
    if(!active)assert(clearCount==1&&!tcHandler&&!errorHandler);
    else assert(!clearCount&&tcHandler&&errorHandler);
    if(ok)assert(!active&&now>=drained&&!device.STATE);
    else assert(play_tone(440,true,true)==ToneStatus::Fault&&starts==1);
}
int main(){
    unsigned staged=0;
    for(unsigned delay:{0u,1u,2u,3u,4u,5u})for(unsigned k=0;k<32;++k){
        reset(975);
        if(delay==0)terminal=1000;
        if(delay==1)pattern=3;
        if(delay==2)terminal=90000;
        if(delay==3)fifoStuck=true;
        if(delay==4)stayBusy=true;
        if(delay==5)immediate=true;
        bool prepared=false;
        const bool ok=play_tone(100+100*k,true,true,[&]{
            assert(!locked&&!prepared&&starts==1&&device.STATE);
            prepared=true;
            assert(active);advance(now+50);
        })==ToneStatus::Complete;
        assert(ok==(delay==0||delay==5));
        assert(prepared==(true));
        assert(!locked);
        if(ok)assert(!device.STATE&&now>=drained);
        ++staged;
    }
    std::printf("D15_LOCAL_PREP_PASS cases=%u\n",staged);
    unsigned cases=0,earlier=0,atAck=0;
    // Hold DMA timing constant. Exercise a still-draining FIFO and a delayed
    // interrupt already seeing an empty FIFO. These are models, not RF timing.
    for(unsigned phaseUs=0;phaseUs<1000;++phaseUs)for(unsigned irqUs:{9800u,10000u}){
        reset(phaseUs);terminal=phaseUs+irqUs;
        const uint32_t initialPhase=phase;
        assert(old_tone(440,true,true)==ToneStatus::Complete);
        const uint32_t oldDetect=detect,oldAck=now,oldSleeps=sleeps,oldPhase=phase;
        reset(phaseUs);terminal=phaseUs+irqUs;phase=initialPhase;
        assert(play_tone(440,true,true)==ToneStatus::Complete);
        verify(true);
        assert(detect<=oldDetect&&now<=oldAck&&phase==oldPhase&&sleeps<oldSleeps);
        earlier+=detect<oldDetect;atAck+=now<oldAck;
    }
    assert(earlier==1998&&atAck==999);
    std::printf("D14_TX_MODEL_PASS pairs=2000 detect_earlier=%u drained_earlier=%u\n",earlier,atAck);
    uint32_t reference=phase,expected[samples];
    for(unsigned hz=100;hz<=4000;++hz){
        reset(hz%1000);
        bool rendered=render(expected,hz,reference);
        assert(rendered&&play_tone(hz,true,true)==ToneStatus::Complete);
        assert(phase==reference&&transferCount==240&&!std::memcmp(pcm,expected,sizeof expected));
        assert(signals==1&&detect==terminal&&sleeps<=2);
        verify(true);++cases;
    }
    for(unsigned p=1;p<32;++p)for(bool early:{false,true}){
        reset();pattern=p;immediate=early;
        if(early)terminal=0;
        const bool ok=(p&5)&&!(p&26);
        assert((play_tone(440,true,true)==ToneStatus::Complete)==ok);
        verify(ok);++cases;
    }
    reset();pattern=0;terminal=90000;
    assert(play_tone(440,true,true)==ToneStatus::Fault&&detect==30000&&!signals);verify(false);
    reset();stayBusy=true;
    assert(play_tone(440,true,true)==ToneStatus::Fault&&now>=29000);verify(false);
    reset();fifoStuck=true;
    assert(play_tone(440,true,true)==ToneStatus::Fault&&now>=29000);verify(false);
    reset();stopped=12500;drained=13500;
    assert(play_tone(440,true,true)==ToneStatus::Complete&&now==14000);verify(true);
    reset();active=true;assert(play_tone(440,true,true)==ToneStatus::Fault&&!starts);
    reset();assert(play_tone(99,true,true)==ToneStatus::Rejected&&!starts);
    assert(play_tone(440,false,true)==ToneStatus::Rejected&&!starts);
    assert(play_tone(440,true,false)==ToneStatus::Rejected&&!starts);
    for(unsigned count=1;count<=240;++count){
        reset();int16_t mono[samples]{};
        terminal=count*41;drained=count*42;
        assert(play_pcm(mono,count,true,true)==ToneStatus::Complete&&transferCount==count);
        verify(true);
    }
    std::printf("D14_TX_PASS tone_irq=%u pcm=240 timeout quiet fifo wrap sticky\n",cases);
}
"""
with tempfile.TemporaryDirectory(prefix="g11-tx-") as tmp:
    p=Path(tmp)
    (p/"audio_samples.hpp").write_bytes(samples)
    (p/"flags.inc").write_text(core[core.index("alignas(4)"):core.index("inline bool inactive()")]+core[core.index("enum class ToneStatus"):core.index("inline ToneStatus play(")])
    (p/"prior.hpp").write_text(adapt(before).replace("play_tone","old_tone").replace("play_pcm","old_pcm").replace("transfer_prepared","old_transfer"))
    (p/"output.hpp").write_text(adapt(src))
    (p/"test.cpp").write_text(test)
    for flags in (["-O2"],["-O1","-fsanitize=undefined","-fno-sanitize-recover=all"]):
        exe=p/"tx"
        subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror",*flags,
                        "-I"+str(t),str(p/"test.cpp"),"-o",str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
