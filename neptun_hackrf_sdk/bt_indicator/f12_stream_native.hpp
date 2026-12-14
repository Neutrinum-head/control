// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rx_bt_adapter.hpp"
#include "f12_stream_core.hpp"
#include "f12_stream_wire.hpp"
// Dedicated controlled laboratory energy mode. The old finite owner and this
// stream owner are mutually exclusive. No transmit, decoding or raw storage.
namespace neptun::f12::stream::native_rx {
using namespace neptun_rx;
static_assert(CH_FREQUENCY==1000,"cursor tick proof requires exact kernel tick");
// DMA never targets the private copy consumed by DSP.
alignas(4) static uint32_t ring[slots][raw_count/2]{};
alignas(4) static uint32_t copy[raw_count/2]{};
alignas(4) static dma_hw::channel::LLI links[slots]{};
static Cursor cursor{};
static Observation previous{};
static uint32_t consumed=0;
static bool owned=false;
static unsigned next_index(){const auto p=channel.next_lli();for(unsigned i=0;i<slots;++i)if(p==&links[i])return i;return slots;}
static bool enabled(){return (LPC_GPDMA->CH[portapack::sgpio_gpdma_channel_number].CONFIG&1u)!=0;}
static bool clean(){return enabled()&&!(LPC_GPDMA->INTERRSTAT&channel_mask);}
// The pinned SDK invokes callbacks under chSysLockFromIsr. Cursor accesses
// by the event thread are also under chSysLock; no worker owns these fields.
static void tc(){cursor.irq(next_index(),chTimeNow());EventDispatcher::events_flag_isr(EVT_MASK_SPECTRUM);}
static void err(){cursor.fail();EventDispatcher::events_flag_isr(EVT_MASK_SPECTRUM);}
static bool start(){
    if(owned||capture_pending()||ownership_fault||!dma_inactive())return false;
    if(!initialized){sgpio.init();initialized=true;}
    if(!prepare_disabled_gate()){gate_fault();return false;}
    sgpio.configure(baseband::Direction::Receive);sgpio.streaming_disable();
    asm volatile("dsb" ::: "memory");
    if(!disable_asserted()){gate_fault();return false;}
    constexpr dma_hw::channel::Control ctl{raw_count/2,0,0,2,2,0,1,0,1,0,0,0,1};
    constexpr dma_hw::channel::Config cfg{0,0,0,dma_hw::FlowControl::PeripheralToMemory_DMAControl,1,1,0,0,0};
    for(unsigned i=0;i<slots;++i)links[i]={reinterpret_cast<uint32_t>(&LPC_SGPIO->REG_SS[0]),reinterpret_cast<uint32_t>(ring[i]),reinterpret_cast<uint32_t>(&links[(i+1)&3u]),ctl};
    chSysLock();
    if(!dma_inactive()){chSysUnlock();ownership_fault=true;return false;}
    previous={};consumed=0;cursor.start(chTimeNow());
    channel.configure(links[0],cfg);channel.set_handlers(tc,err);
#if defined(PORTAPACK_BASEBAND_DMA_NO_SYNC)
    LPC_GPDMA->SYNC|=1u;
#endif
    owned=true;asm volatile("dmb" ::: "memory");channel.enable();sgpio.streaming_enable();chSysUnlock();return true;
}
enum class Read:uint8_t{None,Data,Gap,Fault};
static Read take(bool& contiguous,uint32_t& tick){
    contiguous=false;
    if(!owned||ownership_fault)return Read::Fault;
    chSysLock();const auto a=cursor.read(),older=cursor.older();const auto before=next_index();const auto started=chTimeNow();const bool ok=clean();const bool pending_tc=(LPC_GPDMA->INTTCSTAT&channel_mask)!=0;chSysUnlock();
    if(a.fault||!ok||before>=slots||uint32_t(started-a.tick)>MS2ST(100))return Read::Fault;
    if(!a.serial||a.serial==consumed)return Read::None;
    if(before!=a.next||pending_tc||uint32_t(started-a.tick)>1u){consumed=a.serial;previous={};return Read::Gap;}
    const auto selected=pending(a,older,consumed);
    consumed=selected.serial;
    // Latest cursor/LLI stays the copy proof, even when taking the older
    // of two adjacent completions. Never lend a ring pointer to DSP.
    const volatile uint32_t* src=ring[(selected.next+slots-2u)&3u];
    asm volatile("dmb" ::: "memory");
    for(unsigned j=0;j<raw_count/2;++j)copy[j]=src[j];
    asm volatile("dmb" ::: "memory");
    chSysLock();const auto b=cursor.read();const auto after=next_index();const uint32_t elapsed=chTimeNow()-started;const bool still=clean();const bool next_tc=(LPC_GPDMA->INTTCSTAT&channel_mask)!=0;chSysUnlock();
    if(b.fault||!still||after>=slots)return Read::Fault;
    if(!copy_admitted(a,b,before,after,elapsed,ok&&still&&!next_tc)){consumed=a.serial;previous={};return Read::Gap;}
    contiguous=adjacent(previous,selected);previous=selected;tick=selected.tick-2u;return Read::Data;
}
static bool backlog(){chSysLock();const auto a=cursor.read();const bool pending_data=owned&&!a.fault&&a.serial>consumed;chSysUnlock();return pending_data;}
inline Iq sample(unsigned n){const uint32_t v=copy[n>>1]>>((n&1u)*16u);return {int8_t(v&255u),int8_t((v>>8)&255u)};}
static bool stop(){
    if(!owned)return !ownership_fault&&dma_inactive();
    chSysLock();auto& cfg=LPC_GPDMA->CH[portapack::sgpio_gpdma_channel_number].CONFIG;
    if(cfg&1u)cfg|=1u<<18;
    asm volatile("dsb" ::: "memory");chSysUnlock();
    const auto at=chTimeNow();while((cfg&(1u<<17))&&chTimeNow()-at<MS2ST(20))chThdSleepMilliseconds(1);
    chSysLock();if((cfg&enable_active_mask)==1u)channel.disable();asm volatile("dsb" ::: "memory");
    sgpio.streaming_disable();LPC_SGPIO->CTRL_ENABLE=0;asm volatile("dsb" ::: "memory");
    const bool quiet=dma_inactive()&&LPC_SGPIO->CTRL_ENABLE==0&&disable_asserted();
    if(quiet){channel.set_handlers(nullptr,nullptr);channel.clear_interrupts();owned=false;}
    else ownership_fault=true;
    asm volatile("dsb" ::: "memory");chSysUnlock();return quiet&&!ownership_fault;
}
}

namespace neptun::f12::stream::native_audio {
namespace hw=lpc43xx::gpdma;
constexpr unsigned tx=portapack::i2s0_tx_gpdma_channel_number;
static_assert(tx==2&&portapack::i2s0_rx_gpdma_channel_number==3,"pinned allocation");
static constexpr auto& dma=hw::channels[tx];
constexpr uint32_t E=1u,A=1u<<17,H=1u<<18;
constexpr unsigned frames=audio::PcmBlocks::block_frames, silence=2, none=3;
// Two single-use prepared buffers and one immutable zero buffer. No cyclic
// PCM replay: only a confirmed TC can release an active block for reuse.
alignas(4) static uint32_t stereo[3][frames]{};
static unsigned active_slot=none,ready_slot=none;
static bool owned=false,running=false,failed=false,tc_seen=false,primed=false;
static uint32_t started=0,underruns=0,played=0;
static bool inactive(){return !(LPC_GPDMA->CH[tx].CONFIG&(E|A));}
static bool clock_ready(){
    constexpr uint32_t mask=1u|(255u<<2)|(1u<<11)|(31u<<24);
    constexpr uint32_t rate24=(1u<<2)|(1u<<11)|(8u<<24);
    return (LPC_CGU->IDIVD_CTRL.word&mask)==rate24&&LPC_CGU->BASE_AUDIO_CLK.CLK_SEL==15u&&
        !LPC_CGU->BASE_AUDIO_CLK.PD&&(LPC_I2S0->DAO&0x1fu)==1u&&(LPC_I2S0->DMA2&2u)&&
        !(LPC_GPDMA->CH[portapack::i2s0_rx_gpdma_channel_number].CONFIG&(E|A));
}
static bool arm_locked(unsigned slot){
    if(!inactive()||slot>silence||(LPC_GPDMA->INTERRSTAT&(1u<<tx))){failed=true;return false;}
    constexpr hw::channel::Control ctl{frames,4,4,2,2,0,1,1,0,0,0,0,1};
    constexpr hw::channel::Config cfg{0,10,10,hw::FlowControl::MemoryToPeripheral_DMAControl,1,1,0,0,0};
    const hw::channel::LLI desc{reinterpret_cast<uint32_t>(stereo[slot]),reinterpret_cast<uint32_t>(&LPC_I2S0->TXFIFO),0,ctl};
    dma.configure(desc,cfg);active_slot=slot;tc_seen=false;started=chTimeNow();asm volatile("dmb" ::: "memory");dma.enable();return true;
}
static void advance_locked(){
    if(!running||failed||!tc_seen||!inactive())return;
    if(active_slot<silence){bump(played);primed=true;}
    const unsigned next=ready_slot==none?silence:ready_slot;ready_slot=none;
    if(next==silence&&primed)bump(underruns);
    arm_locked(next);
}
static void tc(){tc_seen=true;if(LPC_GPDMA->INTERRSTAT&(1u<<tx))failed=true;advance_locked();EventDispatcher::events_flag_isr(EVT_MASK_SPECTRUM);}
static void err(){failed=true;EventDispatcher::events_flag_isr(EVT_MASK_SPECTRUM);}
static bool start(){
    if(owned||failed||!inactive()||!clock_ready())return false;
    chSysLock();if(!inactive()){chSysUnlock();return false;}
    active_slot=ready_slot=none;primed=tc_seen=false;underruns=played=0;
    owned=running=true;dma.set_handlers(tc,err);const bool ok=arm_locked(silence);chSysUnlock();return ok;
}
static void drop_prepared(){chSysLock();ready_slot=none;chSysUnlock();}
static bool service(audio::Session& s){
    if(!owned)return false;
    int16_t mono[frames];
    chSysLock();
    if(!clock_ready()||failed||!running||(LPC_GPDMA->INTERRSTAT&(1u<<tx))||chTimeNow()-started>=MS2ST(30)){failed=true;chSysUnlock();return false;}
    // A terminal IRQ may precede E/A retirement. Never reconfigure until
    // A is clear; explicit TC is required before clearing E.
    if(tc_seen&&(LPC_GPDMA->CH[tx].CONFIG&(E|A))==E)dma.disable();
    if(tc_seen)advance_locked();
    if(failed){chSysUnlock();return false;}
    if(ready_slot==none&&s.pending()>=frames){
        const unsigned slot=active_slot==0?1:0;
        if(s.take(mono,frames,true)!=audio::PcmBlocks::Read::Audio){failed=true;chSysUnlock();return false;}
        for(unsigned j=0;j<frames;++j){const uint32_t v=uint16_t(mono[j]);stereo[slot][j]=v|(v<<16);}
        asm volatile("dmb" ::: "memory");ready_slot=slot;
    }
    chSysUnlock();return true;
}
static void stats(uint32_t& missing,uint32_t& completed){chSysLock();missing=underruns;completed=played;chSysUnlock();}
static bool stop(){
    if(!owned)return inactive();
    chSysLock();running=false;ready_slot=none;auto& cfg=LPC_GPDMA->CH[tx].CONFIG;if(cfg&E)cfg|=H;asm volatile("dsb" ::: "memory");chSysUnlock();
    const auto at=chTimeNow();while((cfg&A)&&chTimeNow()-at<MS2ST(20))chThdSleepMilliseconds(1);
    chSysLock();if((cfg&(E|A))==E)dma.disable();asm volatile("dsb" ::: "memory");const bool quiet=inactive();
    if(quiet){dma.set_handlers(nullptr,nullptr);dma.clear_interrupts();owned=false;active_slot=none;tc_seen=false;}
    else failed=true;
    asm volatile("dsb" ::: "memory");chSysUnlock();return quiet;
}
}
namespace neptun::f12::stream {
class Runtime {
    Core core_{};
    stream_wire::Report report_{};
    native::Frame frame_{};
    uint32_t id_=0,snapshot_tick_=0,read_max_=0,dsp_max_=0;
    bool session_=false,fault_=false,seen_=false;
    uint8_t faults_=0;
    bool gap(){native_audio::drop_prepared();return core_.gap();}
    void fail(uint8_t cause){
        faults_|=cause;fault_=true;
        if(!native_rx::stop())faults_|=stream_wire::RxRetire;
        if(!native_audio::stop())faults_|=stream_wire::AudioRetire;
    }
public:
    bool session()const{return session_;}
    uint32_t read_max()const{return read_max_;}
    uint32_t dsp_max()const{return dsp_max_;}
    void abort(){fail(stream_wire::CoreStart);}
    bool start(uint32_t id){
        if(session_||fault_||!id||id<=id_)return false;
        id_=id;session_=true;seen_=false;snapshot_tick_=0;read_max_=dsp_max_=0;
        if(!native_audio::start()){fail(stream_wire::AudioStart);return false;}
        if(!native_rx::start()){fail(stream_wire::RxStart);return false;}
        if(!core_.start(id,true,true)){fail(stream_wire::CoreStart);return false;}
        return true;
    }
    void service(){
        if(!session_||fault_)return;
        if(!native_audio::service(core_.pcm())){fail(stream_wire::AudioService);return;}
        const auto read_at=chTimeNow();
        bool contiguous=false;uint32_t tick=0;const auto read=native_rx::take(contiguous,tick);
        const auto dsp_at=chTimeNow();
        if(read==native_rx::Read::Fault){fail(stream_wire::RxService);return;}
        if(read==native_rx::Read::None)return;
        if(read==native_rx::Read::Gap){if(!gap())fail(stream_wire::CoreService);seen_=false;return;}
        const uint32_t read_ticks=dsp_at-read_at;if(read_ticks>read_max_)read_max_=read_ticks;
        if(seen_&&!contiguous&&!gap()){fail(stream_wire::CoreService);return;}
        seen_=true;
        for(unsigned half=0;half<2;++half){
            const auto* prev=core_.latest();const uint32_t previous=prev?prev->sequence:0;
            const auto result=core_.process(chunk_count,half||contiguous,true,[half](unsigned n){return native_rx::sample(half*chunk_count+n);});
            if(result==Core::Result::Fault){fail(stream_wire::CoreService);return;}
            if(result==Core::Result::Gap){native_audio::drop_prepared();seen_=false;return;}
            const auto* latest=core_.latest();if(latest&&latest->sequence!=previous)snapshot_tick_=tick;
            if(!native_audio::service(core_.pcm())){fail(stream_wire::AudioService);return;}
        }
        const uint32_t dsp_ticks=chTimeNow()-dsp_at;if(dsp_ticks>dsp_max_)dsp_max_=dsp_ticks;
        // A coalesced event may have left the second proven completion
        // pending. Schedule one bounded service, never spin or wait for RX.
        if(native_rx::backlog())EventDispatcher::events_flag(EVT_MASK_SPECTRUM);
    }
    bool stop(){
        if(!session_)return false;
        const bool rx=native_rx::stop(),tx=native_audio::stop();
        if(!rx)faults_|=stream_wire::RxRetire;
        if(!tx)faults_|=stream_wire::AudioRetire;
        // A historical failed retirement remains a sticky ownership fault.
        if(!rx||!tx||(faults_&(stream_wire::RxRetire|stream_wire::AudioRetire))){fault_=true;return false;}
        // A DSP/session fault must not falsify the independent physical
        // retirement proof. It remains sticky and requires image exit.
        if(!fault_&&!core_.stop(rx,tx)){faults_|=stream_wire::CoreService;fault_=true;}
        session_=false;return true;
    }
    bool publish(volatile native::Mailbox& slot){
        report_.state=fault_?(session_?stream_wire::State::Fault:stream_wire::State::RetiredFault):session_?stream_wire::State::Running:stream_wire::State::Stopped;
        report_.faults=faults_;report_.session=id_;report_.sequence=0;report_.feature.scope.count=0;report_.peak=0;report_.age=0;
        report_.gaps=core_.gaps();report_.clips=core_.clips();report_.blocks=core_.blocks();
        native_audio::stats(report_.underruns,report_.audio_blocks);
        if(!fault_&&session_){const auto* f=core_.latest();if(f){report_.feature=*f;report_.sequence=f->sequence;report_.peak=core_.peak();report_.age=chTimeNow()-snapshot_tick_;}core_.request_snapshot();}
        if(!stream_wire::encode(report_,frame_))return false;
        native::invalidate(slot);native::clear_ack(slot);native::commit(slot,frame_);return true;
    }
    bool faulted()const{return fault_;}
};
}
