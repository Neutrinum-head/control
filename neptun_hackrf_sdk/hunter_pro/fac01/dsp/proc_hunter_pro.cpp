// SPDX-License-Identifier: GPL-2.0-or-later
// HP03 target candidate for Mayhem pin 834076356ef40c1cd5160a920ce6d912e83db427.
// Conducted fixed-window RX bench only. Not ARM-built or hardware-qualified.
#include "baseband_processor.hpp"
#include "baseband_thread.hpp"
#include "event_m4.hpp"
#include "portapack_shared_memory.hpp"
#include "spec_an_dsp.hpp"
#include "fft_f86.hpp"
#include "p02_sdk_bridge.hpp"
#include "rx_capture_guard.hpp"
#include "gpdma.hpp"
#include "portapack_dma.hpp"
#include "hal.h"
#include "hunter_audio_m4.hpp"
#include <array>
#include <cstring>
#include <memory>
#include <new>
#include <type_traits>
#ifndef PRALINE
#error P02 is a PRALINE source candidate only
#endif
namespace {
using namespace hunter_pro::p02;
static_assert(CH_FREQUENCY==1000,"tick units");
static_assert(sizeof(void*)==4,"target pointer ABI");
static_assert(sizeof(complex8_t)==2,"STANDARD IQ format");
static_assert(fft_n==spec_an::kDmaBufferSamples,"whole DMA block");
// Large buffers accounted in M4 BSS rather than thread stack/heap.
alignas(4) static std::array<int8_t,fft_n*2> iq_slot{};
static std::array<spec_an::dsp::CFloat,fft_n> fft_work{};
static std::array<float,spec_an::kMaxFft/4+1> sine{};
static std::array<float,fft_n> power{};
// Large non-zero aggregates otherwise put every zero sample into .data.
static_assert(std::is_trivially_destructible<Measurement>::value,"dispatch lifetime");
alignas(Measurement) static unsigned char measurement_arena[sizeof(Measurement)];
static Measurement* measurement;
static Status snapshot{};
static neptun_hunter_audio::AudioDma notification_audio{};
class Processor final:public BasebandProcessor {
public:
    Processor(){spec_an::dsp::init_sin_table(sine.data());}
    ~Processor() override {active_=false;barrier();if(!notification_audio.stop()){chDbgPanic("HP08 audio stop");for(;;){}}}
    void execute(const buffer_c8_t& buffer) override {
        // Only the stock DMA thread calls execute(). No rendering or SD.
        if(!active_)return;
        if(bridge_->mailbox.live.callbacks!=UINT32_MAX)++bridge_->mailbox.live.callbacks;
        auto& live=bridge_->mailbox.live;
        if(settle_left_){--settle_left_;reject(live.drop_settle);return;}
        if(full_||notified_){reject(live.drop_busy);return;}
        if(buffer.count!=fft_n||buffer.sampling_rate!=fs_hz||!buffer.p){reject(live.drop_format);return;}
        const uintptr_t src=reinterpret_cast<uintptr_t>(buffer.p);
        const auto tick_begin=chTimeNow();
        const uint32_t cycle_begin=hal_lld_get_counter_value(),before=shared_memory.m4_dma_xfr_count;
        auto& channel=LPC_GPDMA->CH[portapack::sgpio_gpdma_channel_number];
        hunter_f6::CaptureGuard guard;
        if(!guard.begin(src,channel.DESTADDR,guard_cycles_)){reject(live.drop_cursor);return;}
        barrier();
        // Stock 4-byte-aligned DMA source. Use explicit word accesses rather than an
        // opaque byte-copy library path; GCC may_alias is required by the pinned toolchain.
        typedef uint32_t alias_word __attribute__((may_alias));
        const volatile alias_word* in=reinterpret_cast<const volatile alias_word*>(buffer.p);
        auto* out=reinterpret_cast<alias_word*>(iq_slot.data());
        for(unsigned i=0;i<iq_slot.size()/4;i+=4){out[i]=in[i];out[i+1]=in[i+1];out[i+2]=in[i+2];out[i+3]=in[i+3];}
        barrier();
        const auto dest=channel.DESTADDR;
        const uint32_t delta=shared_memory.m4_dma_xfr_count-before;
        const uint32_t elapsed=hal_lld_get_counter_value()-cycle_begin;
        if(!guard.finish(src,dest,elapsed,delta,uint32_t(chTimeNow()-tick_begin))){reject(live.drop_time);return;}
        tick_=chTimeNow();dma_missed_=shared_memory.m4_buffer_missed;
        if(captured_!=UINT32_MAX)++captured_;
        bridge_->mailbox.live.captured=captured_;
        barrier();full_=true;
        EventDispatcher::events_flag(EVT_MASK_SPECTRUM);
    }
    void on_message(const Message* const m) override {
        if(m->id==Message::ID::AudioBeep){
            const auto& b=*static_cast<const AudioBeepMessage*>(m);
            using neptun_notification::Mode;
            if(active_&&bridge_&&b.sample_rate==24000){
                if(b.freq==1000&&b.duration_ms==80)(void)notification_audio.start(Mode::beep);
                else if(b.freq==800&&b.duration_ms==120)(void)notification_audio.start(Mode::two_tone);
            }
            return;
        }
        if(m->id==Message::ID::SpecAnConfig){
            if(active_)return;
            const auto& c=*static_cast<const SpecAnConfigMessage*>(m);
            if(c.gen!=private_generation||c.sampling_rate!=fs_hz||c.fft_log2n!=11||!c.shared)return;
            auto* b=reinterpret_cast<Bridge*>(c.shared);
            if(reinterpret_cast<uintptr_t>(b)%alignof(Bridge))return;
            barrier();
            if(bridge_&&bridge_!=b)return;
            if(!measurement->configure(b->mailbox.config))return;
            const bool first_bind=!bridge_;
            bridge_=b;const auto& cfg=b->mailbox.config;
            first_=cfg.frame.first;end_=cfg.frame.end;
            if(first_bind){session_origin_=chTimeNow();frame_id_=0;}
            snapshot={};
            last_publish_=0;
            learn_seen_=b->mailbox.learn_request;sweep_=cfg.sweep!=0;notified_=false;sequence_=cfg.frame.settings_id;
            settle_left_=4;full_=false;epoch_=cfg.gain_epoch;baseline_learning_=cfg.baseline_mode==1;prior_omitted_=0;
            // 40 us per full segment, conservative for a maximum 40 MS/s standard IQ
            // stream. DWT counter frequency and live cursor still need hardware qualification.
            guard_cycles_=(hal_lld_get_counter_frequency()/1000000u)*40u;
            barrier();active_=true;
            if(first_bind)baseband_thread_.start();
            barrier();bridge_->mailbox.bound=magic;
            return;
        }
        if(m->id==Message::ID::SpectrumStreamingConfig){
            const auto& c=*static_cast<const SpectrumStreamingConfigMessage*>(m);
            if(c.mode==SpectrumStreamingConfigMessage::Mode::Stopped){
                active_=false;barrier();
                if(full_&&bridge_&&bridge_->mailbox.live.cancelled!=UINT32_MAX)++bridge_->mailbox.live.cancelled;
                full_=false;
                if(bridge_){
                    snapshot.captured=captured_;snapshot.skipped=skipped_;
                    bridge_->mailbox.final_status(snapshot);
                    barrier();bridge_->mailbox.stopped=magic;
                }
            }
            return;
        }
        if(m->id!=Message::ID::UpdateSpectrum||!active_||!full_||!bridge_)return;
        // DSP on the event thread; producer cannot overwrite a full slot.
        barrier();
        const uint32_t stamp=tick_, missed=dma_missed_,dsp_begin=hal_lld_get_counter_value();
        spec_an::dsp::load_block(fft_work.data(),iq_slot.data(),11);
        // Single accepted survey frame per tuned window; preserve overlapping
        // acquisition for learning and fixed-frequency operation.
        const bool hold=hunter_f86::hold_input_until_result(sweep_,baseline_learning_);
        if(!hold){barrier();full_=false;}
        hunter_f86::fft_qualified(fft_work.data(),sine.data());
        // Only the qualified central bins are consumed; retain the same FFT and Hann math.
        // Exact stock Hann taps and normalization; direct assignment instead
        // of accumulating the preceding frame or clearing + normalizing separately.
        constexpr float norm=1.0f/(128.0f*fft_n*0.5f),scale=norm*norm;
        for(unsigned k=first_;k<end_;++k){
            const unsigned j=(k+fft_n/2)&(fft_n-1);
            const auto& x=fft_work[j];const auto& lo=fft_work[(j-1)&(fft_n-1)];const auto& hi=fft_work[(j+1)&(fft_n-1)];
            const float re=0.5f*x.re-0.25f*(lo.re+hi.re),im=0.5f*x.im-0.25f*(lo.im+hi.im);
            power[k]=(re*re+im*im)*scale;
        }
        if(learn_seen_!=bridge_->mailbox.learn_request){learn_seen_=bridge_->mailbox.learn_request;(void)measurement->start_learning();}
        auto& box=bridge_->mailbox;
        const uint32_t frame=++frame_id_;
        ObservationContext context{&box.events,uint32_t(stamp-session_origin_),epoch_,frame};
        const Report& r=measurement->process(power,stamp,emit_observation,&context);
        saturating_inc(processed_total_);if(r.state==State::invalid)saturating_inc(invalid_total_);
        box.live.processed=processed_total_;box.live.invalid=invalid_total_;box.live.reference_count=r.reference_count;
        const uint32_t omitted=r.omitted-prior_omitted_;prior_omitted_=r.omitted;
        box.live.detector_omitted=saturating_add(box.live.detector_omitted,omitted);
        const uint32_t cycles=hal_lld_get_counter_value()-dsp_begin,lat=uint32_t(chTimeNow()-stamp);
        box.live.dsp_cycles=cycles;if(cycles>box.live.dsp_max)box.live.dsp_max=cycles;
        if(r.event_count&&lat>box.live.latency_max_ms)box.live.latency_max_ms=lat;
        const bool state_changed=snapshot.state!=r.state;
        snapshot=static_cast<const Status&>(r);
        snapshot.processed=processed_total_;snapshot.invalid=invalid_total_;
        snapshot.captured=captured_;snapshot.skipped=skipped_;snapshot.dma_missed_raw=missed;
        snapshot.report_dropped=coalesced_;
        // No duplicate FFT or event calculation. The cumulative event table is
        // never thrown away when the consumer has not acknowledged a snapshot.
        if(state_changed||!last_publish_||uint32_t(stamp-last_publish_)>=100u){
            if(box.publish_status(snapshot)){last_publish_=stamp;}
            else saturating_inc(coalesced_);
        }
        // One bounded notification per retuned window, delivered independently of rendering.
        if(sweep_&&!notified_&&r.raw_valid&&r.state!=State::invalid&&(!baseline_learning_||r.reference_count>=bridge_->mailbox.config.reference_frames)){
            const SpecAnCapturedMessage message{private_generation,sequence_};
            if(shared_memory.application_queue.push(message)){notified_=true;barrier();}
        }
        if(hold){barrier();full_=false;}
    }
private:
    struct ObservationContext{EventPipe* pipe;uint32_t ms,epoch,frame;};
    static void emit_observation(void* opaque,const hunter_pro::Event& e){
        auto& c=*static_cast<ObservationContext*>(opaque);Observation v{};
        v.khz=hunter_pro::rf_positive_khz(e.frequency_hz);v.session_ms=c.ms;
        v.width_khz=e.width_hz>0?uint32_t(e.width_hz/1000.0f+0.5f):0;v.epoch=c.epoch;v.frame=c.frame;
        v.db10=int32_t(e.level_dbfs*10);v.bg10=int32_t(e.background_dbfs*10);v.bin=e.peak_bin;
        (void)c.pipe->push(v); // FIFO owns its explicit loss counter; do not double count.
    }
    void reject(volatile uint32_t& reason){if(reason!=UINT32_MAX)++reason;if(skipped_!=UINT32_MAX)++skipped_;bridge_->mailbox.live.skipped=skipped_;}
    uint32_t guard_cycles_=0,sequence_=0,learn_seen_=0,epoch_=0,processed_total_=0,invalid_total_=0,session_origin_=0,frame_id_=0,prior_omitted_=0;
    volatile uint32_t settle_left_=0;
    bool sweep_=false,baseline_learning_=false;
    volatile bool notified_=false;
    Bridge* bridge_=nullptr;
    volatile bool active_=false,full_=false;
    volatile uint32_t tick_=0,dma_missed_=0,captured_=0,skipped_=0;
    uint32_t coalesced_=0,last_publish_=0;
    unsigned first_=0,end_=0;
    // Starts only after the dedicated P02 M0 owner supplies its contract.
    BasebandThread baseband_thread_{fs_hz,this,baseband::Direction::Receive,false};
};
}
int main(){
    measurement=::new(static_cast<void*>(measurement_arena)) Measurement{};
    {EventDispatcher dispatcher{std::make_unique<Processor>()};dispatcher.run();}
    // Destruction joins the stock DMA thread. M0 must keep RX clocks running
    // until this acknowledgement, then release/restore the radio state.
    hunter_pro::p02::barrier();shared_memory.clear_baseband_ready();hunter_pro::p02::barrier();
    return 0;
}
