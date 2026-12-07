// SPDX-License-Identifier: GPL-2.0-or-later
// SPECTRUM F5 only. A finite DMA descriptor stream with immutable slots.
// The qualified shared finite RX adapter is not modified.
#pragma once
#include "rx_m4_adapter.hpp"
namespace neptun_rx {
namespace stream {
constexpr eventmask_t done_event=EVENT_MASK(30);
static_assert((done_event&(EVT_MASK_BASEBAND|EVT_MASK_SPECTRUM))==0,"private DMA event");
alignas(4) static baseband::sample_t extra[7][capture_samples];
alignas(4) static dma_hw::channel::LLI chain[8];
static baseband::sample_t* block(unsigned i){return i?extra[i-1]:samples;}
static void done(){complete_irq=true;EventDispatcher::events_flag_isr(done_event);}
static void error(){error_irq=true;EventDispatcher::events_flag_isr(done_event);}
static CaptureStatus capture(unsigned n){
    if(!n||n>8||ownership_fault||!dma_inactive()){
        ownership_fault=true;return CaptureStatus::OwnershipFault;
    }
    if(!initialized){sgpio.init();initialized=true;}
    if(!prepare_disabled_gate())return gate_fault();
    sgpio.configure(baseband::Direction::Receive);
    sgpio.streaming_disable();
    asm volatile("dsb" ::: "memory");
    if(!disable_asserted())return gate_fault();
    constexpr dma_hw::channel::Config config{
        0,0,0,dma_hw::FlowControl::PeripheralToMemory_DMAControl,1,1,0,0,0};
    for(unsigned i=0;i<n;++i){
        const dma_hw::channel::Control control{1024,0,0,2,2,0,1,0,1,0,0,0,unsigned(i+1==n)};
        chain[i]={reinterpret_cast<uint32_t>(&LPC_SGPIO->REG_SS[0]),
            reinterpret_cast<uint32_t>(block(i)),
            i+1<n?reinterpret_cast<uint32_t>(&chain[i+1]):0u,control};
    }
    (void)chEvtWaitAnyTimeout(done_event,TIME_IMMEDIATE);
    chSysLock();
    complete_irq=false;error_irq=false;
    channel.configure(chain[0],config);
    channel.set_handlers(done,error);
#if defined(PORTAPACK_BASEBAND_DMA_NO_SYNC)
    LPC_GPDMA->SYNC |= 1u;
#endif
    asm volatile("dmb" ::: "memory");
    channel.enable();sgpio.streaming_enable();
    chSysUnlock();
    const auto start=chTimeNow();
    while(!complete_irq&&!error_irq){
        const auto elapsed=chTimeNow()-start;
        if(elapsed>=MS2ST(100))break;
        (void)chEvtWaitAnyTimeout(done_event,MS2ST(100)-elapsed);
    }
    chSysLock();
    sgpio.streaming_disable();channel.disable();LPC_SGPIO->CTRL_ENABLE=0;
    chSysUnlock();
    const auto stop=chTimeNow();
    while(!dma_inactive()&&chTimeNow()-stop<MS2ST(20))chThdSleepMilliseconds(1);
    chSysLock();
    const bool failed=error_irq||(LPC_GPDMA->INTERRSTAT&channel_mask);
    const bool finished=complete_irq&&channel.next_lli()==nullptr;
    const bool quiet=dma_inactive()&&LPC_SGPIO->CTRL_ENABLE==0&&disable_asserted();
    channel.set_handlers(nullptr,nullptr);channel.clear_interrupts();
    asm volatile("dsb" ::: "memory");chSysUnlock();
    (void)chEvtWaitAnyTimeout(done_event,TIME_IMMEDIATE);
    if(!quiet){ownership_fault=true;return CaptureStatus::OwnershipFault;}
    if(failed)return CaptureStatus::DmaError;
    return finished?CaptureStatus::Complete:CaptureStatus::NoData;
}
}
}
