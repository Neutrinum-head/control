// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ch.h"
#include "gpdma.hpp"
#include "portapack_dma.hpp"
#include "audio_samples.hpp"
namespace neptun_audio {
// One owning M4 translation unit. Only channel TX2; no global DMA reset.
// M0 must own audio output, establish 24 kHz clock and mute/restore separately.
namespace hw=lpc43xx::gpdma;
static constexpr size_t tx=portapack::i2s0_tx_gpdma_channel_number;
static_assert(tx==2&&portapack::sgpio_gpdma_channel_number==0,"DMA allocation");
static constexpr auto& channel=hw::channels[tx];
alignas(4) static uint32_t pcm[samples];
static volatile bool done=false,failed=false;
static bool sticky_fault=false;
static uint32_t phase=0;
static void tc(){done=true;}
static void err(){failed=true;}
inline bool inactive(){return !(LPC_GPDMA->CH[tx].CONFIG&((1u<<0)|(1u<<17)));}
enum class ToneStatus:uint8_t{Complete,Rejected,Fault};
inline ToneStatus play(uint32_t hz,bool exclusive_audio,bool clock_ready){
 if(sticky_fault)return ToneStatus::Fault;
 if(!exclusive_audio||!clock_ready||hz<100||hz>4000)return ToneStatus::Rejected;
 if(!inactive()){sticky_fault=true;return ToneStatus::Fault;}
 if(!render(pcm,hz,phase))return ToneStatus::Rejected;
 constexpr hw::channel::Control control{samples,4,4,2,2,0,1,1,0,0,0,0,1};
 constexpr hw::channel::Config config{0,10,10,hw::FlowControl::MemoryToPeripheral_DMAControl,1,1,0,0,0};
 const hw::channel::LLI descriptor{reinterpret_cast<uint32_t>(pcm),reinterpret_cast<uint32_t>(&LPC_I2S0->TXFIFO),0,control};
 chSysLock();
 done=false;failed=false;channel.configure(descriptor,config);channel.set_handlers(tc,err);
 asm volatile("dmb" ::: "memory");channel.enable();chSysUnlock();
 const auto start=chTimeNow();
 while(!done&&!failed&&chTimeNow()-start<MS2ST(30))chThdSleepMilliseconds(1);
 chSysLock();channel.disable();chSysUnlock();
 const auto stop=chTimeNow();
 while(!inactive()&&chTimeNow()-stop<MS2ST(20))chThdSleepMilliseconds(1);
 chSysLock();
 const bool ok=inactive()&&done&&!failed&&!(LPC_GPDMA->INTERRSTAT&(1u<<tx));
 channel.set_handlers(nullptr,nullptr);channel.clear_interrupts();
 asm volatile("dsb" ::: "memory");chSysUnlock();
 if(!ok){sticky_fault=true;return ToneStatus::Fault;}
 return ToneStatus::Complete;
}
inline bool released(){return !sticky_fault&&inactive();}
}
