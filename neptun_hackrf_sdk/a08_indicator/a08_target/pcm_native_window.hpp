// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "pcm_window_dsp.hpp"
#include "rx_cycle.hpp"
#include <new>
#include <type_traits>
// Include only from the existing sole RX processor, after rx_m4_adapter.
// Finite unique descriptors reuse four storage slots. No cyclic LLI,
// second RF owner, RF rate change, or permanent large buffer in MUT/TONE.
namespace neptun_indicator::pcm_window {
namespace rx=neptun_rx;
namespace hw=neptun_rx::dma_hw;
// One native RX transaction boundary for both finite measurement and PCM.
// The existing adapter owns the channel, IRQ flags and static IQ buffer.
// The pinned GPDMA IRQ invokes callbacks with the ChibiOS ISR lock held.
// A counting semaphore latches an early IRQ; it also preserves the finite
// 100ms timeout. The physical stop/ownership check remains authoritative.
static Semaphore finite_signal;
static void finite_tc(){
   rx_cycle::terminal_irq(rx::complete_irq,rx::error_irq,false,[]{chSemSignalI(&finite_signal);});
}
static void finite_error(){
   rx_cycle::terminal_irq(rx::complete_irq,rx::error_irq,true,[]{chSemSignalI(&finite_signal);});
}
static __attribute__((noipa)) bool start_rx(const hw::channel::LLI& descriptor,bool irq_wait=false){
    if(rx::ownership_fault||!rx::dma_inactive()){rx::ownership_fault=true;return false;}
    if(!rx::initialized){rx::sgpio.init();rx::initialized=true;}
    if(!rx::prepare_disabled_gate()){rx::gate_fault();return false;}
    rx::sgpio.configure(baseband::Direction::Receive);rx::sgpio.streaming_disable();
    asm volatile("dsb" ::: "memory");
    if(!rx::disable_asserted()){rx::gate_fault();return false;}
    constexpr hw::channel::Config cfg{0,0,0,hw::FlowControl::PeripheralToMemory_DMAControl,1,1,0,0,0};
    chSysLock();
    if(!rx::dma_inactive()){chSysUnlock();rx::ownership_fault=true;return false;}
    rx::complete_irq=false;rx::error_irq=false;
    // Only the sole serialized owner can arm, after prior quiescence.
    // Initialize under the lock before installing handlers/enabling DMA.
    if(irq_wait)chSemInit(&finite_signal,0);
    rx::channel.configure(descriptor,cfg);
    rx::channel.set_handlers(irq_wait?finite_tc:rx::tc_handler,irq_wait?finite_error:rx::err_handler);
#if defined(PORTAPACK_BASEBAND_DMA_NO_SYNC)
    LPC_GPDMA->SYNC|=1u;
#endif
    asm volatile("dmb" ::: "memory");rx::channel.enable();rx::sgpio.streaming_enable();chSysUnlock();
    return true;
}
static __attribute__((noipa)) bool stop_rx(bool& done,bool& error){
    chSysLock();rx::sgpio.streaming_disable();rx::channel.disable();
    LPC_SGPIO->CTRL_ENABLE=0;chSysUnlock();
    const auto at=chTimeNow();
    while(!rx::dma_inactive()&&chTimeNow()-at<MS2ST(20))chThdSleepMilliseconds(1);
    chSysLock();
    const bool quiet=rx::dma_inactive()&&LPC_SGPIO->CTRL_ENABLE==0&&rx::disable_asserted();
    done=rx::complete_irq;error=rx::error_irq||(LPC_GPDMA->INTERRSTAT&rx::channel_mask);
    if(quiet){rx::channel.set_handlers(nullptr,nullptr);rx::channel.clear_interrupts();}
    else rx::ownership_fault=true;
    asm volatile("dsb" ::: "memory");chSysUnlock();return quiet;
}
static rx::CaptureStatus finite_capture(){
    constexpr hw::channel::Control ctl{1024,0,0,2,2,0,1,0,1,0,0,0,1};
    const hw::channel::LLI descriptor{reinterpret_cast<uint32_t>(&LPC_SGPIO->REG_SS[0]),
        reinterpret_cast<uint32_t>(rx::samples),0,ctl};
    if(!start_rx(descriptor,true))return rx::CaptureStatus::OwnershipFault;
    // Do not round every finite RX completion up to a scheduler tick.
    // A signal before the wait is retained. Timeout is not proof of DMA
    // retirement; the unchanged stop below snapshots TC/error and gate.
    (void)chSemWaitTimeout(&finite_signal,MS2ST(100));
    bool done=false,error=false;
    if(!stop_rx(done,error))return rx::CaptureStatus::OwnershipFault;
    if(error)return rx::CaptureStatus::DmaError;
    return done?rx::CaptureStatus::Complete:rx::CaptureStatus::NoData;
}
// A bounded two-descriptor chain into the ORIGINAL IQ buffer. Both
// destinations are disjoint; no circular reuse or second DMA owner.
// Keep descriptor storage alive even on uncertain physical retirement.
alignas(4) static hw::channel::LLI split_tail;
class SplitCapture {
    uint32_t began_{},waited_{};
    bool active_{};
    rx::CaptureStatus status_{rx::CaptureStatus::NoData};
    static constexpr unsigned half=rx::capture_samples/2;
    static_assert(half==1024,"two equal IQ halves");
    bool pending_time()const{return uint32_t(chTimeNow()-began_)<MS2ST(100);}
    bool close(bool full){
        if(!active_)return status_==rx::CaptureStatus::Complete;
        bool done=false,error=false;
        const bool quiet=stop_rx(done,error);
        active_=false;
        status_=!quiet?rx::CaptureStatus::OwnershipFault:error?rx::CaptureStatus::DmaError:
            full&&done?rx::CaptureStatus::Complete:rx::CaptureStatus::NoData;
        return status_==rx::CaptureStatus::Complete;
    }
public:
    bool begin(){
        if(active_||rx::ownership_fault||!rx::dma_inactive()){
            status_=rx::CaptureStatus::OwnershipFault;return false;
        }
        waited_=0;status_=rx::CaptureStatus::NoData;
        constexpr hw::channel::Control ctl{half/2,0,0,2,2,0,1,0,1,0,0,0,1};
        const auto src=reinterpret_cast<uint32_t>(&LPC_SGPIO->REG_SS[0]);
        split_tail={src,reinterpret_cast<uint32_t>(rx::samples+half),0,ctl};
        const hw::channel::LLI head{src,reinterpret_cast<uint32_t>(rx::samples),
            reinterpret_cast<uint32_t>(&split_tail),ctl};
        began_=chTimeNow();
        if(!start_rx(head,true)){status_=rx::CaptureStatus::OwnershipFault;return false;}
        active_=true;return true;
    }
    bool ready(unsigned base){
        if(!active_)return status_==rx::CaptureStatus::Complete;
        const auto at=chTimeNow();
        if(base==0){
            // The first TC proves all writes for descriptor one. If both
            // TCs coalesced, the prefix is still complete. Never count IRQs
            // to infer completion of the second descriptor.
            if(!rx::complete_irq&&!rx::error_irq&&pending_time())
                (void)chSemWaitTimeout(&finite_signal,MS2ST(100)-uint32_t(at-began_));
            if(!rx::complete_irq||rx::error_irq){close(false);waited_+=uint32_t(chTimeNow()-at);return false;}
            asm volatile("dmb" ::: "memory");
            waited_+=uint32_t(chTimeNow()-at);return true;
        }
        if(base!=half){close(false);waited_+=uint32_t(chTimeNow()-at);return false;}
        // Last LLI auto-disables the DMA channel. Do not read the suffix
        // while either enable or FIFO-active is asserted. Final register
        // readback must match the planned descriptor and extent, even if
        // its IRQ was coalesced with the first.
        while(!rx::dma_inactive()&&!rx::error_irq&&pending_time())chThdSleepMilliseconds(1);
        const auto& reg=LPC_GPDMA->CH[portapack::sgpio_gpdma_channel_number];
        const auto end=reinterpret_cast<uint32_t>(rx::samples+rx::capture_samples);
        const bool full=rx_cycle::split_complete(rx::dma_inactive(),rx::error_irq,
            reg.LLI,reg.CONTROL,reg.DESTADDR,end);
        const bool ok=close(full);
        waited_+=uint32_t(chTimeNow()-at);return ok;
    }
    void abort(){if(active_)close(false);}
    rx::CaptureStatus status()const{return status_;}
    uint32_t waited()const{return waited_;}
};
class NativeWindow {
    struct Storage {
        alignas(4) uint32_t ring[slots][chunk/2];
        alignas(4) hw::channel::LLI links[max_chunks];
    };
    static_assert(CH_USE_HEAP&&CH_USE_MEMCORE&&!CH_USE_MALLOC_HEAP,"pinned M4 heap");
    static_assert(std::is_trivially_destructible<Storage>::value&&alignof(Storage)<=MEM_ALIGN_SIZE,"DMA storage lifetime/alignment");
    Storage* storage_{};
    int16_t output_[frames];
    unsigned valid_{};
    Playable playable_{};
    bool owned_{};
    bool progress(unsigned total,unsigned& current)const{
        if(rx::complete_irq){current=total;return true;}
        const auto p=rx::channel.next_lli();
        if(!p){current=total-1;return true;}
        const uintptr_t a=reinterpret_cast<uintptr_t>(p);
        const uintptr_t b=reinterpret_cast<uintptr_t>(&storage_->links[0]);
        if(a<=b||a-b>=total*sizeof(hw::channel::LLI)||(a-b)%sizeof(hw::channel::LLI))return false;
        current=unsigned((a-b)/sizeof(hw::channel::LLI))-1u;return true;
    }
    bool decode(Decoder& trial,Batch& batch,uint32_t rate,unsigned block){
        const volatile uint32_t* src=storage_->ring[block&(slots-1u)];
        asm volatile("dmb" ::: "memory");
        const bool ok=trial.feed(block*chunk,length(rate,block),[src](unsigned j) __attribute__((always_inline)) {
            return unpack(src[j>>1],j);
        },batch);
        asm volatile("dmb" ::: "memory");return ok;
    }
    void commit(Decoder& state,const Decoder& trial,const Batch& batch){
        state=trial;
        for(unsigned j=0;j<batch.used;++j)output_[batch.first+j]=batch.pcm[j];
        valid_+=batch.used;playable_.append(batch.first,batch.used);
    }
    bool stop(bool& done,bool& error){
        const bool quiet=stop_rx(done,error);
        if(quiet)owned_=false;
        return quiet;
    }
public:
    enum class Result:uint8_t{Complete,NoData,Fault};
    ~NativeWindow(){
        // On uncertain ownership, retain both ring and descriptor memory.
        if(storage_&&!owned_)chHeapFree(storage_);
    }
    bool released()const{return !owned_&&!rx::ownership_fault;}
    unsigned valid_frames()const{return valid_;}
    unsigned play_frames()const{return playable_.size();}
    const int16_t* data()const{return output_+playable_.first;}
    Result capture(simple_demod::Mode mode,uint32_t rate,int32_t shift){
        valid_=0;playable_={};
        Decoder state;
        if(!state.begin(mode,rate,shift))return Result::NoData;
        if(owned_||rx::ownership_fault||!rx::dma_inactive())return Result::Fault;
        if(!storage_){
            // Same conservative admission as the project's CAL heap.
            // Stock ordinary new panics on allocation failure; use the
            // actual ChibiOS null-returning allocator instead.
            constexpr size_t reserve=16384,header=8,bytes=sizeof(Storage);
            size_t heap=0;const size_t core=chCoreStatus();
            const size_t fragments=chHeapStatus(nullptr,&heap);
            if(core>SIZE_MAX-heap||core+heap<bytes+reserve+header||
               ((core<header||core-header<bytes)&&(!fragments||heap/fragments<bytes)))
                return Result::NoData;
            void* raw=chHeapAlloc(nullptr,bytes);
            if(!raw)return Result::NoData;
            size_t after=0;chHeapStatus(nullptr,&after);
            if(chCoreStatus()+after<reserve){chHeapFree(raw);return Result::NoData;}
            storage_=::new(raw) Storage;
        }
        const unsigned total=chunks(rate);
        for(unsigned j=0;j<total;++j){
            const bool final=j+1==total;
            const hw::channel::Control ctl{length(rate,j)/2,0,0,2,2,0,1,0,1,0,0,0,final?1u:0u};
            storage_->links[j]={reinterpret_cast<uint32_t>(&LPC_SGPIO->REG_SS[0]),
                reinterpret_cast<uint32_t>(storage_->ring[j&(slots-1u)]),
                final?0u:reinterpret_cast<uint32_t>(&storage_->links[j+1]),ctl};
        }
        if(!start_rx(storage_->links[0]))return Result::Fault;
        owned_=true;
        unsigned next=0,last=0;bool bad=false;
        const auto began=chTimeNow();
        while(!rx::complete_irq&&!rx::error_irq&&chTimeNow()-began<MS2ST(30)){
            unsigned before=0;
            if(!progress(total,before)||before<last){bad=true;break;}
            last=before;
            const unsigned first=first_safe(before,total);
            if(next<first)next=first;
            if(next>=before)continue;
            Decoder trial=state;Batch batch{};
            const bool ok=decode(trial,batch,rate,next);
            unsigned after=0;
            if(!progress(total,after)||after<before){bad=true;break;}
            last=after;
            if(ok&&!rx::error_irq&&admitted(next,before,after,total))commit(state,trial,batch);
            ++next;
        }
        bool done=false,error=false;
        // Snapshot final TC/error under lock after quiescence and before
        // interrupt cleanup; do not miss an error at the stop boundary.
        if(!stop(done,error)||bad){valid_=0;playable_={};return Result::Fault;}
        if(!done||error){valid_=0;playable_={};return Result::NoData;}
        const unsigned first=first_safe(total,total);
        if(next<first)next=first;
        for(;next<total;++next){
            Decoder trial=state;Batch batch{};
            if(decode(trial,batch,rate,next))commit(state,trial,batch);
        }
        playable_.shape(output_,mode==simple_demod::Mode::AM);
        return valid_?Result::Complete:Result::NoData;
    }
};
static_assert(slots==4&&frames<=255,"bounded audio transport");
}
