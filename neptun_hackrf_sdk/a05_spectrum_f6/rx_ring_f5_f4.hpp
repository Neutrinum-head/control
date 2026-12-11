// SPDX-License-Identifier: GPL-2.0-or-later
// PRALINE wide LIVE only. Hardware ring never targets immutable DSP slots.
// No circular DMA is active for CSV, calibration or narrow acquisition.
#pragma once
#include "rx_stream_f5.hpp"
#include "scan_session_f5_f3.hpp"
#include <cstring>
namespace neptun_rx { namespace ring {
alignas(4) static baseband::sample_t raw[2][capture_samples];
alignas(4) static dma_hw::channel::LLI lli[2];
static bool running=false;
static uint32_t copy_budget=0;
static volatile bool fault_irq=false;
// Failure reason for the current capture, separate from physical STOP ACK.
static uint8_t diagnostic=0;
static void fault(){fault_irq=true;}
// SysTick is already configured by pinned HAL for core-clock 1 kHz.
// Read only CTRL/VAL/LOAD (CTRL read clears COUNTFLAG, not the IRQ).
// 1/16 tick = 62.5 us < a 102.4 us DMA block at 20 MS/s.
// Reject zero/expired time and every SysTick wrap, so an unseen LLI wrap
// cannot validate stale/mixed samples. Never reconfigure the OS timer.
static bool clock_start(){
    if((SysTick->CTRL&7u)!=7u||SysTick->LOAD<32000u)return false;
    copy_budget=(SysTick->LOAD+1u)/16u;
    const auto a=SysTick->VAL;
    asm volatile("dsb\n isb\n nop\n nop" ::: "memory");
    return SysTick->VAL!=a;
}
static CaptureStatus start(){
    diagnostic=6;
    if(running||ownership_fault||!dma_inactive()){
        ownership_fault=true;return CaptureStatus::OwnershipFault;
    }
    if(!initialized){sgpio.init();initialized=true;}
    if(!prepare_disabled_gate())return gate_fault();
    sgpio.configure(baseband::Direction::Receive);sgpio.streaming_disable();
    asm volatile("dsb" ::: "memory");
    if(!disable_asserted())return gate_fault();
    if(!clock_start()){diagnostic=1;return CaptureStatus::NoData;}
    // Only error interrupts: no 9.8 kHz terminal-count event storm.
    constexpr dma_hw::channel::Control control{1024,0,0,2,2,0,1,0,1,0,0,0,0};
    constexpr dma_hw::channel::Config config{
        0,0,0,dma_hw::FlowControl::PeripheralToMemory_DMAControl,1,0,0,0,0};
    for(unsigned i=0;i<2;++i)lli[i]={
        reinterpret_cast<uint32_t>(&LPC_SGPIO->REG_SS[0]),
        reinterpret_cast<uint32_t>(raw[i]),
        reinterpret_cast<uint32_t>(&lli[i^1u]),control};
    chSysLock();fault_irq=false;
    channel.configure(lli[0],config);channel.set_handlers(nullptr,fault);
#if defined(PORTAPACK_BASEBAND_DMA_NO_SYNC)
    LPC_GPDMA->SYNC|=1u;
#endif
    asm volatile("dmb" ::: "memory");
    running=true;channel.enable();sgpio.streaming_enable();chSysUnlock();
    diagnostic=0;return CaptureStatus::Complete;
}
// Stock next_lli convention: completed index=(next+ring_size-2)%ring_size.
// For a two-block ring this is simply next. Require two observed changes
// AFTER the caller's RF settle, so the accepted whole block is fresh.
static int position(){
    const auto q=channel.next_lli();
    return q==&lli[0]?0:q==&lli[1]?1:-1;
}
static CaptureStatus copy(baseband::sample_t* out,unsigned count,unsigned timeout_ms=10){
    diagnostic=6;
    if(!running||!out||ownership_fault||count<256||count>capture_samples||(count&(count-1u)))return CaptureStatus::OwnershipFault;
    // target_dsp uses only the tail of each 2048-C8 capture. Keep the same
    // sample indices, DMA geometry and coherence deadline; copy no unused data.
    const unsigned first=capture_samples-count;
    int prev=position();unsigned fresh=0;diagnostic=2;
    const auto start_tick=chTimeNow();
    while(chTimeNow()-start_tick<MS2ST(timeout_ms)){
        if(fault_irq||(LPC_GPDMA->INTERRSTAT&channel_mask)){diagnostic=5;return CaptureStatus::DmaError;}
        if(!channel.is_enabled()||prev<0){diagnostic=6;ownership_fault=true;return CaptureStatus::OwnershipFault;}
        const int pos=position();
        if(pos<0){diagnostic=6;ownership_fault=true;return CaptureStatus::OwnershipFault;}
        if(pos==prev)continue;
        prev=pos;if(fresh<2)++fresh;
        if(fresh<2)continue;
        chSysLock();
        (void)SysTick->CTRL; // clear previous COUNTFLAG inside the lock
        const auto before=SysTick->VAL;
        const int slot=position();
        if(slot==pos){
            asm volatile("dmb" ::: "memory");
            std::memcpy(out+first,raw[unsigned(slot)]+first,count*sizeof(raw[0][0]));
            asm volatile("dmb" ::: "memory");
        }
        const int after=position();
        const auto end_tick=SysTick->VAL;
        const auto ctrl=SysTick->CTRL;
        const bool dma_error=fault_irq||(LPC_GPDMA->INTERRSTAT&channel_mask);
        const bool enabled=channel.is_enabled();
        const bool coherent=slot==pos&&after==slot&&neptun_scan::copy_window(before,end_tick,ctrl,copy_budget)&&!dma_error&&enabled;
        chSysUnlock();
        if(coherent){diagnostic=0;return CaptureStatus::Complete;}
        if(dma_error){diagnostic=5;return CaptureStatus::DmaError;}
        if(!enabled||slot<0||after<0){diagnostic=6;ownership_fault=true;return CaptureStatus::OwnershipFault;}
        diagnostic=(slot!=pos||after!=slot)?3:(before==end_tick?8:4);
        // Drop uncertain data. The DSP scheduler never sees a rejected copy.
    }
    return CaptureStatus::NoData;
}
static bool stop(){
    // Serialized by the M4 event owner; no copy or FFT is in flight here.
    chSysLock();
    sgpio.streaming_disable();channel.disable();LPC_SGPIO->CTRL_ENABLE=0;
    chSysUnlock();
    const auto t=chTimeNow();
    while(!dma_inactive()&&chTimeNow()-t<MS2ST(20))chThdSleepMilliseconds(1);
    chSysLock();
    const bool quiet=dma_inactive()&&LPC_SGPIO->CTRL_ENABLE==0&&disable_asserted();
    channel.set_handlers(nullptr,nullptr);channel.clear_interrupts();
    asm volatile("dsb" ::: "memory");chSysUnlock();
    if(!quiet){ownership_fault=true;return false;}
    running=false;return !ownership_fault;
}
} }
