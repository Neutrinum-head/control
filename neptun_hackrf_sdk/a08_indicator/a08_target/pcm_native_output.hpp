// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <type_traits>
// Include only after the pinned CORE audio_service.hpp, in the sole M4
// owner. Reuse its TX2 buffer, handler state, fault latch and exact
// transfer configuration. Finite real PCM only, no repeated/stretched
// samples and no second DMA owner. Native qualification required.
namespace neptun_audio {
// TX2 owns its own signal. The pinned DMA ISR holds the kernel ISR lock
// across both callbacks, including simultaneous completion and error.
struct TxState {
    Semaphore signal;
    volatile uint32_t flags;
};
static TxState output;
constexpr uint32_t tx_complete=1,tx_failed=2;
static __attribute__((noinline)) void tx_terminal(uint32_t event){
    const uint32_t prior=output.flags;
    output.flags=prior|event;
    if(!prior)chSemSignalI(&output.signal);
}
static void tx_tc(){tx_terminal(tx_complete);}
static void tx_error(){tx_terminal(tx_failed);}
// Same TX2 transfer and physical drain for generated TONE and real PCM.
struct NoWork { void operator()()const{} };
template<class Prepare=NoWork>
static inline ToneStatus transfer_prepared(unsigned count,Prepare prepare={}){
    if(sticky_fault)return ToneStatus::Fault;
    if(!count||count>samples)return ToneStatus::Rejected;
    const hw::channel::Control control{count,4,4,2,2,0,1,1,0,0,0,0,1};
    constexpr hw::channel::Config config{0,10,10,hw::FlowControl::MemoryToPeripheral_DMAControl,1,1,0,0,0};
    const hw::channel::LLI descriptor{reinterpret_cast<uint32_t>(pcm),reinterpret_cast<uint32_t>(&LPC_I2S0->TXFIFO),0,control};
    chSysLock();
    if(!inactive()){chSysUnlock();sticky_fault=true;return ToneStatus::Fault;}
    output.flags=0;
    chSemInit(&output.signal,0);
    channel.configure(descriptor,config);channel.set_handlers(tx_tc,tx_error);
    asm volatile("dmb" ::: "memory");channel.enable();
    // Prepare only local data during TX2. An early IRQ remains latched.
    if constexpr(!std::is_same_v<Prepare,NoWork>){
        const auto start=chTimeNow();
        chSysUnlock();
        prepare();
        chSysLock();
        const uint32_t elapsed=chTimeNow()-start;
        if(elapsed<MS2ST(30))(void)chSemWaitTimeoutS(&output.signal,MS2ST(30)-elapsed);
    }else (void)chSemWaitTimeoutS(&output.signal,MS2ST(30));
    channel.disable();chSysUnlock();
    const auto stop=chTimeNow();
    while(!inactive()&&chTimeNow()-stop<MS2ST(20))chThdSleepMilliseconds(1);
    chSysLock();
    const bool quiet=inactive();
    const bool ok=quiet&&output.flags==tx_complete&&!(LPC_GPDMA->INTERRSTAT&(1u<<tx));
    if(quiet){channel.set_handlers(nullptr,nullptr);channel.clear_interrupts();}
    asm volatile("dsb" ::: "memory");chSysUnlock();
    if(!ok){sticky_fault=true;return ToneStatus::Fault;}
    const auto began=chTimeNow();
    while((LPC_I2S0->STATE&(15u<<16))&&chTimeNow()-began<MS2ST(20))chThdSleepMilliseconds(1);
    if(LPC_I2S0->STATE&(15u<<16)){sticky_fault=true;return ToneStatus::Fault;}
    return ToneStatus::Complete;
}
template<class Prepare=NoWork>
inline ToneStatus play_tone(uint32_t hz,bool exclusive_audio,bool clock_ready,Prepare prepare={}){
    if(sticky_fault)return ToneStatus::Fault;
    if(!exclusive_audio||!clock_ready||hz<100||hz>4000)return ToneStatus::Rejected;
    if(!inactive()){sticky_fault=true;return ToneStatus::Fault;}
    if(!render(pcm,hz,phase))return ToneStatus::Rejected;
    return transfer_prepared(samples,prepare);
}
inline ToneStatus play_pcm(const int16_t* mono,unsigned count,bool exclusive_audio,bool clock_ready){
    if(sticky_fault)return ToneStatus::Fault;
    if(!mono||!count||count>samples||!exclusive_audio||!clock_ready)return ToneStatus::Rejected;
    if(!inactive()){sticky_fault=true;return ToneStatus::Fault;}
    for(unsigned j=0;j<count;++j){const uint32_t v=uint16_t(mono[j]);pcm[j]=v|(v<<16);}
    return transfer_prepared(count);
}
}
