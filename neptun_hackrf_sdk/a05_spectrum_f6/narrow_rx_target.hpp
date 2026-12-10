// SPDX-License-Identifier: GPL-2.0-or-later
// F11 target-only adapter. Must not be enabled until clock, SGPIO cadence,
// DMA throughput, stack, linker and wire geometry qualification complete.
#pragma once
#include "rx_finite_f7.hpp"
#include "dma_continuity.hpp"
#include "narrow_capture.hpp"
#include "target_dsp.hpp"
#include <cstring>
namespace neptun_f11 {
namespace ring_hw {
using namespace neptun_rx;
alignas(4) static baseband::sample_t raw[4][capture_samples];
alignas(4) static dma_hw::channel::LLI lli[4];
static DmaContinuity continuity;
static uint32_t epoch_id=0, gap_cycles=0, slice_mask=0;
static bool armed=false, stopping=false, trace_owned=false, count_owned=false;
static volatile bool rejected=false, dma_failed=false;
static systime_t started=0;
static void clock_stop(){
    if(count_owned)DWT->CTRL &= ~DWT_CTRL_CYCCNTENA_Msk;
    if(trace_owned)CoreDebug->DEMCR &= ~CoreDebug_DEMCR_TRCENA_Msk;
    count_owned=trace_owned=false;
}
static bool clock_start(){
    if((SysTick->CTRL&7u)!=7u||CH_FREQUENCY!=1000||SysTick->LOAD<32000u||SysTick->LOAD>204000u)return false;
    trace_owned=!(CoreDebug->DEMCR&CoreDebug_DEMCR_TRCENA_Msk);
    CoreDebug->DEMCR|=CoreDebug_DEMCR_TRCENA_Msk;
    if(DWT->CTRL&DWT_CTRL_NOCYCCNT_Msk){clock_stop();return false;}
    count_owned=!(DWT->CTRL&DWT_CTRL_CYCCNTENA_Msk);
    DWT->CTRL|=DWT_CTRL_CYCCNTENA_Msk;
    asm volatile("dsb\n isb" ::: "memory");
    const auto before=DWT->CYCCNT;
    asm volatile("nop\n nop\n nop" ::: "memory");
    if(DWT->CYCCNT==before){clock_stop();return false;}
    // Qualification precondition: actual 1 kHz core-clock SysTick and
    // 2.5 MSPS C8 input. 1.5 ms < 4 * 819.2 us. Additional wall cap
    // bounds the entire session below any DWT wrap at supported clocks.
    gap_cycles=(SysTick->LOAD+1u)*3u/2u;
    return gap_cycles!=0;
}
static unsigned next_index(){
    const auto p=channel.next_lli();
    for(unsigned i=0;i<4;++i)if(p==&lli[i])return i;
    return 4;
}
static bool gate_open(){
    return LPC_SGPIO->OUT_MUX_CFG[10]==disable_gpio_mux&&
      (LPC_SGPIO->GPIO_OENREG&disable_mask)!=0&&
      (LPC_SGPIO->GPIO_OUTREG&disable_mask)==0&&
      LPC_SGPIO->CTRL_ENABLE==slice_mask&&slice_mask!=0;
}
static DmaContinuity::Snapshot snapshot(){
    // Caller holds the same system lock as the DMA ISR. Hardware can
    // advance during reads; uncertain combinations are rejected.
    const auto tick=DWT->CYCCNT;
    const unsigned next=next_index();
    const bool tc=(LPC_GPDMA->INTTCSTAT&channel_mask)!=0;
    const bool err=dma_failed||(LPC_GPDMA->INTERRSTAT&channel_mask)!=0;
    return {tick,next,tc,err,channel.is_enabled(),gate_open()};
}
static void reject(bool err){
    rejected=true;if(err)dma_failed=true;
    continuity.invalidate();
    sgpio.streaming_disable();
    asm volatile("dsb" ::: "memory");
}
static void on_tc(){
    if(!stopping&&(!armed||!continuity.observe_irq(snapshot())))reject(false);
}
static void on_error(){reject(true);}
static bool quiet(){
    return !armed&&neptun_rx::quiet_after_capture();
}
static RxStatus retire(){
    if(!armed){ownership_fault=true;fault_reason=1;clock_stop();return RxStatus::OwnershipFault;}
    chSysLock();
    stopping=true;
    sgpio.streaming_disable();
    LPC_SGPIO->CTRL_ENABLE=0;
    auto& cfg=LPC_GPDMA->CH[portapack::sgpio_gpdma_channel_number].CONFIG;
    if(cfg&1u)cfg|=1u<<18;
    asm volatile("dsb" ::: "memory");
    chSysUnlock();
    const auto start=chTimeNow();
    while((cfg&(1u<<17))&&chTimeNow()-start<MS2ST(20))chThdSleepMilliseconds(1);
    chSysLock();
    if((cfg&enable_active_mask)==1u)channel.disable();
    asm volatile("dsb" ::: "memory");
    const bool err=dma_failed||(LPC_GPDMA->INTERRSTAT&channel_mask);
    bool repaired=false;
    if(!ownership_fault&&dma_inactive()&&LPC_SGPIO->CTRL_ENABLE==0&&!disable_asserted())
        repaired=prepare_disabled_gate();
    const bool safe=dma_inactive()&&LPC_SGPIO->CTRL_ENABLE==0&&disable_asserted();
    channel.set_handlers(nullptr,nullptr);channel.clear_interrupts();
    asm volatile("dsb" ::: "memory");
    armed=false;stopping=false;capture_pending_flag=false;
    chSysUnlock();
    clock_stop();
    if(!safe||ownership_fault){ownership_fault=true;fault_reason=!dma_inactive()?6:LPC_SGPIO->CTRL_ENABLE?8:3;return RxStatus::OwnershipFault;}
    if(err)return RxStatus::DmaError;
    return rejected||repaired?RxStatus::NoData:RxStatus::Complete;
}
struct Ring {
    bool quiet()const{return ring_hw::quiet();}
    const baseband::sample_t* samples()const{return neptun_rx::samples;}
    RxStatus arm(unsigned epoch){
        if(armed||capture_pending_flag||ownership_fault||!dma_inactive()){
            ownership_fault=true;fault_reason=1;return RxStatus::OwnershipFault;
        }
        if(!initialized){sgpio.init();initialized=true;}
        if(!prepare_disabled_gate()){gate_fault();return RxStatus::OwnershipFault;}
        // Even a failed timing preflight must leave a proven quiet source.
        LPC_SGPIO->CTRL_ENABLE=0;
        asm volatile("dsb" ::: "memory");
        if(!quiet()){gate_fault();return RxStatus::OwnershipFault;}
        if(!clock_start())return RxStatus::NoData;
        sgpio.configure(baseband::Direction::Receive);sgpio.streaming_disable();
        asm volatile("dsb" ::: "memory");
        if(!disable_asserted()){clock_stop();gate_fault();return RxStatus::OwnershipFault;}
        slice_mask=LPC_SGPIO->CTRL_ENABLE;
        constexpr dma_hw::channel::Control control{1024,0,0,2,2,0,1,0,1,0,0,0,1};
        constexpr dma_hw::channel::Config config{0,0,0,dma_hw::FlowControl::PeripheralToMemory_DMAControl,1,1,0,0,0};
        for(unsigned i=0;i<4;++i)lli[i]={reinterpret_cast<uint32_t>(&LPC_SGPIO->REG_SS[0]),
           reinterpret_cast<uint32_t>(raw[i]),reinterpret_cast<uint32_t>(&lli[(i+1u)&3u]),control};
        chSysLock();
        rejected=dma_failed=false;stopping=false;continuity=DmaContinuity{};
        epoch_id=epoch;
        channel.configure(lli[0],config);channel.set_handlers(on_tc,on_error);
#if defined(PORTAPACK_BASEBAND_DMA_NO_SYNC)
        LPC_GPDMA->SYNC|=1u;
#endif
        asm volatile("dmb" ::: "memory");
        started=chTimeNow();armed=true;capture_pending_flag=true;
        channel.enable();sgpio.streaming_enable();
        const bool ok=continuity.begin(epoch,snapshot(),gap_cycles);
        if(!ok)reject(false);
        chSysUnlock();
        if(ok)return RxStatus::Complete;
        return retire();
    }
    RxStatus read(uint32_t& seq){
        const auto wait=DWT->CYCCNT;const auto tick=chTimeNow();
        for(;;){
            if(chTimeNow()-started>=MS2ST(1000)||chTimeNow()-tick>=MS2ST(3)||
               DWT->CYCCNT-wait>gap_cycles)return RxStatus::NoData;
            chSysLock();
            if(rejected||dma_failed){const bool err=dma_failed;chSysUnlock();return err?RxStatus::DmaError:RxStatus::NoData;}
            const auto s=snapshot();
            if(s.error||!s.enabled||!s.source_ok){reject(s.error);chSysUnlock();return s.error?RxStatus::DmaError:RxStatus::NoData;}
            if(s.tc||continuity.produced()==continuity.consumed()){chSysUnlock();continue;}
            DmaContinuity::Ticket ticket;
            const bool claimed=continuity.claim(s,ticket);
            chSysUnlock();
            if(!claimed)return RxStatus::NoData;
            asm volatile("dmb" ::: "memory");
            std::memcpy(neptun_rx::samples,raw[ticket.slot],sizeof raw[0]);
            asm volatile("dmb" ::: "memory");
            chSysLock();
            const bool ok=!rejected&&continuity.commit_copy(snapshot(),ticket);
            chSysUnlock();
            if(!ok||ticket.epoch!=epoch_id)return RxStatus::NoData;
            seq=ticket.seq;return RxStatus::Complete;
        }
    }
    RxStatus retire(){return ring_hw::retire();}
};
} // namespace ring_hw
// This is the real M4 binding, not a replacement FFT. The caller must
// establish the exact RX rate and request/geometry compatibility.
static RxStatus target_narrow(neptun_target::Workspace& ws,Plan p,
        unsigned window,unsigned avg,uint8_t* out,unsigned extent){
    static SimdHalfband19Backend fir;
    ring_hw::Ring rx;
    return acquire_narrow(rx,fir,ws,p,window,avg,
        spec_an::dsp::bit_reverse,neptun_target::fft_qualified,
        neptun_target::quantize_target,out,extent);
}
}
