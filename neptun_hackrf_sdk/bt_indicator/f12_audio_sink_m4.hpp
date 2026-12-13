// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ch.h"
#include "gpdma.hpp"
#include "portapack_dma.hpp"
#include "f12_audio_session.hpp"
// Based on CORE-02B audio_service.hpp (d81022edc573fc719cb52475515742e6a0ec0b74).
// One serialized M4 executor, finite laboratory PCM only. No cyclic replay.
// Caller must establish exclusive codec/clock/TX2 ownership and keep it until
// retirement. No global DMA reset, no RX modification, no clock programming.
namespace neptun::f12::audio::native_sink {
namespace hw=lpc43xx::gpdma;
static constexpr unsigned tx=portapack::i2s0_tx_gpdma_channel_number;
static_assert(tx==2&&portapack::sgpio_gpdma_channel_number==0,"DMA allocation");
static constexpr auto& channel=hw::channels[tx];
constexpr uint32_t enabled=1u,active=1u<<17,halt=1u<<18;
alignas(4) static uint32_t stereo[PcmBlocks::block_frames]{};
static volatile bool done=false,failed=false;
static bool sticky_fault=false;
static void tc(){done=true;}
static void err(){failed=true;}
inline bool inactive(){return !(LPC_GPDMA->CH[tx].CONFIG&(enabled|active));}
inline bool released(){return !sticky_fault&&inactive();}
enum class Status:uint8_t{Audio,Silence,Rejected,Fault};
// Finite one-shot transfer. TC means DMA retirement, not analog playback drained.
// Does not claim uninterrupted audio. The storage stays owned on any stuck DMA.
inline Status submit(Session& session,bool exclusive_audio,bool clock_ready){
    if(sticky_fault)return Status::Fault;
    if(!exclusive_audio||!clock_ready)return Status::Rejected;
    if(!inactive()){sticky_fault=true;return Status::Fault;}
    int16_t mono[PcmBlocks::block_frames];
    const auto r=session.take(mono,PcmBlocks::block_frames,true);
    if(r==PcmBlocks::Read::Fault){sticky_fault=true;return Status::Fault;}
    for(unsigned i=0;i<PcmBlocks::block_frames;++i){
        const auto v=uint32_t(uint16_t(mono[i]));stereo[i]=v|(v<<16);
    }
    constexpr hw::channel::Control ctl{PcmBlocks::block_frames,4,4,2,2,0,1,1,0,0,0,0,1};
    constexpr hw::channel::Config cfg{0,10,10,hw::FlowControl::MemoryToPeripheral_DMAControl,1,1,0,0,0};
    const hw::channel::LLI descriptor{reinterpret_cast<uint32_t>(stereo),reinterpret_cast<uint32_t>(&LPC_I2S0->TXFIFO),0,ctl};
    chSysLock();
    if(!inactive()){chSysUnlock();sticky_fault=true;return Status::Fault;}
    done=false;failed=false;channel.configure(descriptor,cfg);channel.set_handlers(tc,err);
    asm volatile("dmb" ::: "memory");channel.enable();chSysUnlock();
    const auto start=chTimeNow();
    while(!done&&!failed&&chTimeNow()-start<MS2ST(30))chThdSleepMilliseconds(1);
    // NEPTUN SPECTRUM retirement rule: halt before clearing E if A is set.
    chSysLock();
    const bool complete=done&&!failed&&!(LPC_GPDMA->INTERRSTAT&(1u<<tx));
    if(LPC_GPDMA->CH[tx].CONFIG&(enabled|active))LPC_GPDMA->CH[tx].CONFIG|=halt;
    chSysUnlock();
    const auto stop=chTimeNow();
    while((LPC_GPDMA->CH[tx].CONFIG&active)&&chTimeNow()-stop<MS2ST(20))chThdSleepMilliseconds(1);
    chSysLock();
    if(LPC_GPDMA->CH[tx].CONFIG&active){chSysUnlock();sticky_fault=true;return Status::Fault;}
    channel.disable();
    const bool quiet=inactive();
    const bool ok=quiet&&complete&&!failed&&!(LPC_GPDMA->INTERRSTAT&(1u<<tx));
    if(quiet){channel.set_handlers(nullptr,nullptr);channel.clear_interrupts();}
    asm volatile("dsb" ::: "memory");chSysUnlock();
    if(!ok){sticky_fault=true;return Status::Fault;}
    return r==PcmBlocks::Read::Audio?Status::Audio:Status::Silence;
}
}
