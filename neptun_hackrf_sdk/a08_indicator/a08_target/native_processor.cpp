// SPDX-License-Identifier: GPL-2.0-or-later
// Actual external-only INDICATOR processor, one serialized image owner.
// Internal target pending M0 controller, selected-band and audio qualification.
// Use the bounded binary32-compatible validator for the native finite
// owner, independently of resource trial flags. RF_CAL stays exact.
#if !defined(NEPTUN_RF_CAL_ROLE)
#define NEPTUN_A09_NATIVE_FP32_SETUP 1
#endif
#include "event_m4.hpp"
#include "baseband_processor.hpp"
#include "portapack_shared_memory.hpp"
#include "profile_setup_wire.hpp"
#include "native_capture_probe.cpp"
#include "audio_ack.hpp"
#include "gain_reset.hpp"
#include "band_moments.hpp"
#if defined(NEPTUN_RF_CAL_ROLE)
#include "spectral_reference.hpp"
#endif
#include "rx_cycle.hpp"
#include "rx_mailbox.hpp"
#if !defined(NEPTUN_RF_CAL_ROLE)
#include "scan_release.hpp"
#endif
#include "/core_pin/core_audio/audio_service.hpp"
#if !defined(NEPTUN_RF_CAL_ROLE)
#include "pcm_control.hpp"
#include "pcm_native_output.hpp"
#include "pcm_native_window.hpp"
#include "native_fp32.hpp"
#endif
#include <memory>
#include <new>

namespace {
namespace cfg=neptun_indicator::profile_setup;
namespace bt=neptun_indicator::bench_transaction;
namespace ch=neptun_indicator::channel;
namespace ipc=neptun_ipc;
namespace bp=neptun_indicator::band_plan;
namespace diag=neptun_indicator::rf_diag;
namespace gr=neptun_indicator::gain_reset;
namespace rc=neptun_indicator::rx_cycle;
namespace mb=neptun_indicator::rx_mailbox;
#if defined(NEPTUN_RF_CAL_ROLE)
namespace sr=neptun_indicator::spectral_reference;
namespace an=neptun_indicator::adaptive_noise;
#endif
#if !defined(NEPTUN_RF_CAL_ROLE)
namespace pc=neptun_indicator::pcm_control;
namespace pw=neptun_indicator::pcm_window;
namespace nf=neptun_indicator::native_fp32;
#endif
// One reusable FFT workspace; allocated on demand, never per channel or
// per DMA block. Candidate only until a measured RF response is provided.
#if defined(NEPTUN_RF_CAL_ROLE)
using NoiseScratch=sr::CompactScratch;
#endif
// Channel-owned coefficients survive round-robin retuning. Filter delay
// elements are still cleared on every finite block (no continuity claim).
struct Channel {
#if defined(NEPTUN_RF_CAL_ROLE)
    neptun_indicator::target_state::NativeState state;
#else
    nf::State state;
#endif
    bp::Config rf;
#if defined(NEPTUN_RF_CAL_ROLE) && !defined(NEPTUN_INDICATOR_WIRE_V1)
    uint32_t measured_usable_hz{};
#endif
#if defined(NEPTUN_RF_CAL_ROLE)
    bt::PulseMemory pulse;
#else
    nf::Pulse pulse;
    neptun_indicator::visit_average::Average average;
#endif
    uint64_t cursor{};
#if defined(NEPTUN_A09_SHARED_WORKSPACE)
    neptun_indicator::band_moments::PreparedCoefficients band{};
#else
    neptun_indicator::band_moments::Workspace band{};
#endif
#if defined(NEPTUN_RF_CAL_ROLE)
    neptun_indicator::band_moments::NoiseBandwidthCache bandwidth{};
#endif
};
static_assert(sizeof(systime_t)==4&&sizeof(shared_memory.bb_data.data)==512,"PRALINE ABI");
bt::Stamp stamp(){
    static uint32_t previous=chTimeNow();
    static uint64_t ticks=0;
    const uint32_t now=chTimeNow(),delta=now-previous;
    if(delta>0x7fffffffu||ticks>UINT64_MAX-delta)return {};
    ticks+=delta;previous=now;
    static_assert(CH_FREQUENCY==1000,"qualified millisecond clock");
    return bt::stamp_milliseconds(ticks);
}
class Processor final:public BasebandProcessor {
public:
    Processor():owns_(setup_.empty()&&neptun_rx::dma_inactive()&&neptun_audio::released()){}
    void execute(const buffer_c8_t&) override {}
    void on_message(const Message* const msg) override {
        if(!owns_||fault_||!msg)return;
        if(msg->id==Message::ID::UpdateSpectrum){run_deferred();return;}
        if(msg->id==Message::ID::SpectrumStreamingConfig){
            const auto mode=static_cast<const SpectrumStreamingConfigMessage*>(msg)->mode;
            if(mode==SpectrumStreamingConfigMessage::Mode::Stopped){
                if(!configured_)configure();
                else if(!deferred_.idle())run_deferred();
                else if(gr::pending(shared_memory.bb_data.data))reset_gain();
#if !defined(NEPTUN_RF_CAL_ROLE)
                else if(pc::pending(shared_memory.bb_data.data))fault_=true; // obsolete PCM request
#endif
                return;}
            if(mode==SpectrumStreamingConfigMessage::Mode::Running){
                uint16_t delay;
#if !defined(NEPTUN_RF_CAL_ROLE)
                uint8_t kind=0;uint32_t source=0;
#endif
                if(!configured_||transaction_==UINT32_MAX||

#if defined(NEPTUN_RF_CAL_ROLE)
                   !mb::read(shared_memory.bb_data.data,{epoch_,transaction_+1},mb::request,delay)
#else
                   !mb::read_mode(shared_memory.bb_data.data,{epoch_,transaction_+1},mb::request,delay,kind,source)
#endif
                   ||
                   !deferred_.queue()){fault_=true;return;}
                EventDispatcher::events_flag(EVT_MASK_SPECTRUM);
                return;
            }
        }
        if(msg->id==Message::ID::AudioBeep){
            const auto* tone=static_cast<const AudioBeepMessage*>(msg);
            const bool rx_idle=!(LPC_GPDMA->CH[portapack::i2s0_rx_gpdma_channel_number].CONFIG&((1u<<0)|(1u<<17)));
            // Clock lease is asserted by the exclusive M0 codec owner at setup.
            // It is not inferred from the message or a successful compilation.
            const ipc::Identity id{epoch_,transaction_};
            if(!configured_||!audio_clock_||!rx_idle||tone->sample_rate!=neptun_audio::sample_rate||
               tone->duration_ms!=10||!neptun_indicator::audio_ack::tone_ready(shared_memory.bb_data.data,512,id)){
                fault_=true;return;
            }
#if defined(NEPTUN_RF_CAL_ROLE)
            const bool played=neptun_audio::play(tone->freq,true,audio_clock_)==neptun_audio::ToneStatus::Complete;
            const auto began=chTimeNow();
            while(played&&(LPC_I2S0->STATE&(15u<<16))&&chTimeNow()-began<MS2ST(20))
                chThdSleepMilliseconds(1);
            const bool drained=played&&neptun_audio::released()&&!(LPC_I2S0->STATE&(15u<<16));
            if(!neptun_indicator::audio_ack::publish(shared_memory.bb_data.data,512,id,tone->freq,drained)||!drained)
                fault_=true;
#else
            cache_.group.clear();
            const auto hz=tone->freq;
            if(!neptun_indicator::audio_ack::play_and_publish(shared_memory.bb_data.data,512,id,hz,
                [&](auto prepare){
                    return neptun_audio::play_tone(hz,true,audio_clock_,prepare)==neptun_audio::ToneStatus::Complete&&
                           neptun_audio::released();
                }))fault_=true;
#endif
            return;
        }
        if(msg->id==Message::ID::RequestSignal){
            const auto* request=static_cast<const RequestSignalMessage*>(msg);
            if(request->signal==RequestSignalMessage::Signal::BeepStopRequest&&!neptun_audio::released())fault_=true;
        }
    }
    bool retire(){
        if(!owns_||fault_||!deferred_.idle()||!neptun_audio::released()||(audio_clock_&&(LPC_I2S0->STATE&(15u<<16)))||neptun_rx::ownership_fault||
           !neptun_rx::dma_inactive()||
           (neptun_rx::initialized&&(!neptun_rx::disable_asserted()||LPC_SGPIO->CTRL_ENABLE)))return false;
        if(producer_.state()==ipc::State::Ready&&!producer_.close(true))return false;
        if(producer_.state()!=ipc::State::Idle)return false;
        states_.reset();return wire_.clear_after_release(true);
    }
private:
    void run_deferred(){
        if(!deferred_.claim())return;
        const ipc::Identity id{epoch_,transaction_+1};
        uint16_t delay=0;
#if !defined(NEPTUN_RF_CAL_ROLE)
        uint8_t kind=0;uint32_t source=0;
#endif
        #if defined(NEPTUN_RF_CAL_ROLE)
        if(!mb::read(shared_memory.bb_data.data,id,mb::request,delay))
#else
        if(!mb::read_mode(shared_memory.bb_data.data,id,mb::request,delay,kind,source))
#endif
        {fault_=true;return;}
#if !defined(NEPTUN_RF_CAL_ROLE)
#endif
        if(delay)chThdSleepMilliseconds(delay);
        uint32_t rails=0;
        capture(rails
#if !defined(NEPTUN_RF_CAL_ROLE)
            ,kind,source
#endif
            );
        if(fault_||transaction_!=id.transaction||producer_.state()!=ipc::State::Ready||!neptun_rx::dma_inactive()||
           neptun_rx::ownership_fault||
           (neptun_rx::initialized&&(!neptun_rx::disable_asserted()||LPC_SGPIO->CTRL_ENABLE))||
           !deferred_.finish(true)){
            fault_=true;return;
        }
        // Only now may the current CORE Request be retired. Its marker is
        // the physical-owner's proof, never merely the CORE result status.
        bool retired=false;
#if defined(NEPTUN_A09_STRUCTURAL) || defined(NEPTUN_A09_DIAG_ONCE)
        const auto result=diag::publish_once(shared_memory.bb_data.data,512,id,last_diag_);
        retired=result==diag::PublishResult::Published;
        // A transport failure is never reclassified as absent diagnostics.
        if(result==diag::PublishResult::InvalidStats){
            if(rails)retired=neptun_indicator::audio_ack::publish(shared_memory.bb_data.data,512,id,rails,true,true);
            else retired=diag::publish_empty(shared_memory.bb_data.data,512,id);
        }
#else
        if(diag::valid(last_diag_))retired=diag::publish(shared_memory.bb_data.data,512,id,last_diag_);
        else if(rails)retired=neptun_indicator::audio_ack::publish(shared_memory.bb_data.data,512,id,rails,true,true);
        else retired=diag::publish_empty(shared_memory.bb_data.data,512,id);
#endif
        if(!retired){fault_=true;return;}
        // Notification is a hint, never the authoritative retirement.
        // Retry boundedly if the stock application queue is temporarily full.
        const SpecAnCapturedMessage message{uint16_t(id.epoch),id.transaction};
        for(unsigned retry=0;retry<4;++retry){
            if(shared_memory.application_queue.push(message))return;
            chThdSleepMilliseconds(1);
        }
    }
    rc::Deferred deferred_;
#if !defined(NEPTUN_RF_CAL_ROLE)
    // Evaluate the common retirement boundary afresh for each command.
    // Never cache physical DMA/codec quiescence across a transaction.
    __attribute__((noipa)) bool retired_quiet()const{
        return producer_.state()==ipc::State::Ready&&neptun_rx::dma_inactive()&&
               neptun_audio::released()&&!(LPC_I2S0->STATE&(15u<<16));
    }
#endif
#if defined(NEPTUN_A09_OUTLINE) && defined(__ARM_ARCH_7EM__)
    __attribute__((noipa))
#endif
    void reset_gain(){
        const ipc::Identity id{epoch_,transaction_};unsigned index=0;
        if(!states_||
#if defined(NEPTUN_RF_CAL_ROLE)
           producer_.state()!=ipc::State::Ready||!neptun_rx::dma_inactive()||
           !neptun_audio::released()||(LPC_I2S0->STATE&(15u<<16))||
#else
           !retired_quiet()||
#endif
           !gr::receive(shared_memory.bb_data.data,512,id,gr::request,index)||index>=count_){
            fault_=true;return;
        }
        auto& c=states_[index];
        // Do not reset the slice cursor; M0 and M4 advance it together.
#if defined(NEPTUN_RF_CAL_ROLE)
        if(!c.state.configure(c.state.settings(),0,7000000000LL)){
#else
        if(!c.state.reset_measurement()){
#endif
            fault_=true;return;
        }
        c.pulse.reset();
#if !defined(NEPTUN_RF_CAL_ROLE)
        c.average.reset();cache_.group.clear();
#endif
        if(!gr::send(shared_memory.bb_data.data,512,id,index,gr::ack))fault_=true;
    }
#if defined(NEPTUN_A09_OUTLINE) && defined(__ARM_ARCH_7EM__)
    __attribute__((noipa))
#endif
    void configure(){
        uint8_t record[cfg::bytes];
        if(!setup_.snapshot(record,cfg::ready)){fault_=true;return;}
        const auto id=cfg::identity(record);
#if defined(NEPTUN_A09_STRUCTURAL) || defined(NEPTUN_A09_M4_SETUP_ONCE)
        neptun_indicator::settings_validation::CheckedSettings checked;
        const bool decoded=cfg::decode_checked(record,id,checked,0,7000000000LL);
        const auto* value=checked.get(0,7000000000LL);
        if(!decoded||!value){
            cfg::ack(record,id,false);setup_.publish(record,cfg::ready);fault_=true;return;
        }
        const auto& settings=*value;
        bool ok=id.index==next_;
#else
        ch::Settings settings{};
        bool ok=cfg::decode(record,id,settings,0,7000000000LL)&&id.index==next_;
#endif
        if(ok&&next_==0){
            ok=id.count<=SIZE_MAX/sizeof(Channel);
            if(ok)states_.reset(new(std::nothrow) Channel[id.count]);
            ok=ok&&bool(states_);
            if(ok){epoch_=id.epoch;count_=id.count;profile_=settings.profile_generation;audio_clock_=id.audio_clock;}
        }
        ok=ok&&states_&&id.epoch==epoch_&&id.count==count_&&
            id.audio_clock==audio_clock_&&settings.profile_generation==profile_&&next_<count_;
        if(ok)for(uint32_t i=0;i<next_;++i)if(states_[i].state.settings().id==settings.id)ok=false;
        if(ok){states_[next_].rf=id.rf;
#if defined(NEPTUN_RF_CAL_ROLE) && !defined(NEPTUN_INDICATOR_WIRE_V1)
            states_[next_].measured_usable_hz=id.usable_hz;
#endif
#if defined(NEPTUN_A09_STRUCTURAL) || defined(NEPTUN_A09_M4_SETUP_ONCE)
            ok=states_[next_].state.configure(checked,0,7000000000LL)&&states_[next_].state.set_running(true);
#else
            ok=states_[next_].state.configure(settings,0,7000000000LL)&&states_[next_].state.set_running(true);
#endif
        }
        if(ok){++next_;configured_=next_==count_;}
        cfg::ack(record,id,ok);
        if(!setup_.publish(record,cfg::ready)||!ok)fault_=true;
    }
#if defined(NEPTUN_RF_CAL_ROLE)
    // Serialized diagnostic consumer of the same last IQ block. The
    // optional outline is measured against the inlined compiler path.
#if defined(NEPTUN_A09_HARMONY) && defined(__ARM_ARCH_7EM__)
    __attribute__((noipa))
#endif
    void measure_noise(Channel& selected,neptun_indicator::band_moments::Workspace& band,
                       uint32_t rate,uint32_t width,int32_t shift,bool decimate){
        sr::Selection bins{};
        // CAL uses the exact measured-plan usable band, never the
        // nominal rate/2 used only for ordinary diagnostics.
#if defined(NEPTUN_INDICATOR_WIRE_V1)
        const uint32_t usable=rate/2;
#else
        const uint32_t usable=selected.measured_usable_hz?selected.measured_usable_hz:rate/2;
#endif
        if(sr::select_band(rate,usable,width,shift,bins)){
            if(!noise_)noise_.reset(new(std::nothrow) NoiseScratch);
            if(noise_){
                const auto e=sr::compact_measure(*noise_,bins,rate,true,[](unsigned i){
                    const auto x=neptun_rx::samples[i];
                    return neptun_dsp::Complex(float(x.real())*0x1p-7f,float(x.imag())*0x1p-7f);
#if defined(NEPTUN_RF_CAL_ROLE)
                },sr::compact_convert);
#else
                },neptun_indicator::simple_spectral_q31::convert);
#endif
                if(e.status==an::Status::Ready){
#if defined(NEPTUN_A09_SHARED_WORKSPACE)
                    // A coefficient/ENBW match is a digital geometry
                    // match only, never a qualified analog background.
                    if(!selected.bandwidth.matches(band,rate,decimate))
                        for(uint32_t j=0;j<count_;++j)
                            if(states_[j].bandwidth.matches(band,rate,decimate)){
                                selected.bandwidth=states_[j].bandwidth;break;
                            }
#endif
                    const auto bw=selected.bandwidth.get(band,rate,decimate);
                    if(bw.effective_hz>0){
                        last_diag_.noise_candidate=diag::candidate(e.density);
                        last_diag_.noise_bw_hz=uint32_t(bw.effective_hz+0.5f);
                    }
                }
            }
        }
    }
#endif
    // Physical finite acquisition, independent of request projection.
    // Same clock boundaries, retirement status, last-block spectral
    // consumer, exact merge order, rails and peak as the previous lambda.
#if !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((noipa,optimize("O2"))) bool measure_buffer(Channel& selected,neptun_indicator::band_moments::Workspace& band,
            const baseband::sample_t* input,uint32_t width,uint32_t rate,int32_t shift,bool decimate,
            uint32_t& rails,neptun_indicator::fractional_moments::Block& out,int32_t offset_hz,
            const diag::Stats* raw=nullptr){
        // Keep both raw and filtered C8 reads inline, including FIR tap pairs.
        const bool ok=neptun_indicator::band_moments::measure(band,[input](unsigned i) __attribute__((always_inline)){
            const auto v=input[i];return neptun_indicator::IQ8{v.real(),v.imag()};
        },width,out,shift,&rails,rate,&last_diag_,decimate,nullptr,
          neptun_indicator::simple_demod::Mode::Off,offset_hz,raw);
#if defined(NEPTUN_A09_SHARED_WORKSPACE)
        if(ok)selected.band.remember(band);
#else
        (void)selected;
#endif
        return ok;
    }
#endif
#if defined(NEPTUN_A09_HARMONY_FULL) && defined(__ARM_ARCH_7EM__)
    __attribute__((noipa))
#endif
    bt::Capture acquire_finite(Channel& selected,neptun_indicator::band_moments::Workspace& band,
            bp::Config rf,uint32_t rate,uint32_t width,int32_t shift,bool decimate,
            uint32_t& rails,neptun_indicator::fractional_moments::Block& b,unsigned blocks
#if !defined(NEPTUN_RF_CAL_ROLE)
            ,bool scan=false
#endif
            ){
        if(!bp::supported(width,rf))return bt::Capture::NoData;
        uint32_t capture_peak=0,capture_ms=0,dsp_ms=0;
#if !defined(NEPTUN_RF_CAL_ROLE)
        // Single-block visits use slot zero (rx::samples) and never
        // prefetch. Multiblock visits alternate slots in the same RF context.
        pw::FinitePair pair;
        const auto armed=chTimeNow();
        if(pair.begin(0)!=neptun_rx::CaptureStatus::Complete)return bt::Capture::Fault;
        capture_ms+=uint32_t(chTimeNow()-armed);
#endif
        for(unsigned block=0;block<blocks;++block){
        last_diag_={};const auto capture_start=chTimeNow();
#if defined(NEPTUN_RF_CAL_ROLE)
        const auto status=neptun_rx::capture();
#else
        const auto status=pair.finish();
#endif
        capture_ms+=uint32_t(chTimeNow()-capture_start);
        if(status==neptun_rx::CaptureStatus::NoData)return bt::Capture::NoData;
        if(status==neptun_rx::CaptureStatus::DmaError)return bt::Capture::DmaError;
        if(status!=neptun_rx::CaptureStatus::Complete)return bt::Capture::Fault;
#if !defined(NEPTUN_RF_CAL_ROLE)
        const unsigned slot=block&1u;
        if(!pair.take(slot))return bt::Capture::Fault;
        if(block+1<blocks){
            const auto at=chTimeNow();
            if(pair.begin(slot^1u)!=neptun_rx::CaptureStatus::Complete)return bt::Capture::Fault;
            capture_ms+=uint32_t(chTimeNow()-at);
        }
        const auto* input=pw::FinitePair::data(slot);
        if(scan&&block+1==blocks){
            // Final physical block, no further DMA is armed for this request.
            const ipc::Identity id{epoch_,transaction_+1};
            uint8_t proof[scan_release_probe::bytes];
            if(!scan_release_probe::encode(proof,id,selected.state.settings().id,
                {true,neptun_rx::dma_inactive()&&neptun_rx::disable_asserted()&&!LPC_SGPIO->CTRL_ENABLE,
                 !neptun_rx::ownership_fault})){
                (void)pair.release(slot);return bt::Capture::Fault;
            }
            neptun_indicator::private_codec::publish(shared_memory.bb_data.data+scan_release_probe::offset,proof,sizeof proof);
            // Loss or replacement of this optional hint cannot replace normal retirement.
            const SpecAnCapturedMessage early{uint16_t(id.epoch),id.transaction};
            (void)shared_memory.application_queue.push(early);
        }
#else
        const auto* input=neptun_rx::samples;
#endif
        const auto dsp_start=chTimeNow();
        neptun_indicator::fractional_moments::Block one{};
#if defined(NEPTUN_RF_CAL_ROLE)
        const bool ok=neptun_indicator::band_moments::measure(band,[input](unsigned i){
            const auto v=input[i];return neptun_indicator::IQ8{v.real(),v.imag()};
        },width,one,shift,&rails,rate,&last_diag_,decimate);
#else
        const bool ok=measure_buffer(selected,band,input,width,rate,shift,decimate,rails,block?one:b,0);
#endif
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(!pair.release(slot)){
            (void)pair.discard();return bt::Capture::Fault;
        }
#endif
#if defined(NEPTUN_RF_CAL_ROLE) && defined(NEPTUN_A09_SHARED_WORKSPACE)
        if(ok)selected.band.remember(band);
#endif
        // Last complete IQ block remains owned by this serialized RX
        // transaction. No additional RF capture or copied IQ buffer.
        // The selected nominal region is merely a diagnostic search
        // region, NOT qualified analog usable bandwidth or ENBW.
#if defined(NEPTUN_RF_CAL_ROLE)
#if defined(NEPTUN_INDICATOR_WIRE_V1)
        if(ok&&block+1==blocks&&selected.state.settings().mode!=ch::Mode::Manual){
#else
        if(ok&&block+1==blocks&&(selected.measured_usable_hz||selected.state.settings().mode!=ch::Mode::Manual)){
#endif
            measure_noise(selected,band,rate,width,shift,decimate);
        }
#else
        (void)selected;
#endif
        dsp_ms+=uint32_t(chTimeNow()-dsp_start);
        last_diag_.capture_ms=capture_ms;
        last_diag_.dsp_ms=dsp_ms;
        last_diag_.coverage=diag::coverage(blocks,block+1);
        diag::retain_capture_peak(last_diag_,capture_peak);
#if defined(NEPTUN_RF_CAL_ROLE)
        if(ok&&!block)b=one;
#endif
        if(!ok||(block&&!neptun_indicator::fractional_moments::merge(b,one,b))){
#if !defined(NEPTUN_RF_CAL_ROLE)
            const auto discarded=pair.discard();
            if(discarded==neptun_rx::CaptureStatus::OwnershipFault)return bt::Capture::Fault;
            if(discarded==neptun_rx::CaptureStatus::DmaError){last_diag_={};rails=0;return bt::Capture::DmaError;}
#endif
            return bt::Capture::NoData;
        }
        }
        return bt::Capture::Complete;
    }
#if defined(NEPTUN_A09_OUTLINE) && defined(__ARM_ARCH_7EM__)
    __attribute__((noipa))
#endif
    void capture(uint32_t& rails
#if !defined(NEPTUN_RF_CAL_ROLE)
                 ,uint8_t kind,uint32_t source
#endif
                 ){
#if !defined(NEPTUN_RF_CAL_ROLE)
        const uint8_t divider=kind>>3;
        kind&=7u;
        const bool muted=kind>=3,solo=kind==4,scan=kind==5;
        const uint8_t sound_mode=muted?3:0;
#endif
        if(!configured_||transaction_==UINT32_MAX){fault_=true;return;}
        if(producer_.state()==ipc::State::Idle&&!producer_.open(epoch_)){fault_=true;return;}
        // One authoritative snapshot and acceptance by the pinned CORE
        // producer; the serialized request cannot change while Pending.
        ipc::IndicatorRequest request{};
        if(!producer_.accept(request)){fault_=true;return;}
        Channel* selected=nullptr;
        for(uint32_t i=0;i<count_;++i)if(states_[i].state.settings().id==request.channel){selected=&states_[i];break;}
        if(!selected){fault_=true;return;}
        rails=0;
        last_diag_={};
        const auto& logical=selected->state.settings().range;
#if defined(NEPTUN_RF_CAL_ROLE)
        const auto slice=bp::slice(logical.start,logical.stop,selected->cursor,selected->rf);
#else
        auto visit_rf=selected->rf;
        if(divider<visit_rf.rate){fault_=true;return;}
        visit_rf.rate=divider;
        const auto slice=bp::slice(logical.start,logical.stop,selected->cursor,visit_rf);
#endif
        const bool fast=bp::fast_visit(true,
            logical.start,logical.stop,slice.start,slice.stop);
#if !defined(NEPTUN_RF_CAL_ROLE)
        const auto plan=bp::plan_visit(slice,visit_rf,false);
        const auto rf=plan.rf;
        const auto rate=plan.rate;
        const auto width=plan.width;
        const auto shift=plan.bins;
        int32_t offset_hz=0;
        // A native visit fits by construction. OFFSET retains the exact
        // Fs/8 mixer and can only reuse its own physical tuning.
        const bool geometry=!source||((shift||!fast)?plan.center==cache_.center:
            rc::covers(cache_.center,plan.center,rate,width,offset_hz));
        const bool decimate=!offset_hz&&neptun_indicator::band_moments::can_decimate(width,rate,shift);
#else
        const auto rf=bp::effective_visit(slice.stop-slice.start,selected->rf,fast);
        const uint32_t rate=bp::sample_rate(rf);
        const auto width=bp::filter_width(slice.stop-slice.start,rf);
        const auto shift=bp::shift(request.start_hz,request.stop_hz,rf);
        const bool decimate=neptun_indicator::band_moments::can_decimate(width,rate,shift);
#endif
#if defined(NEPTUN_A09_SHARED_WORKSPACE)
        auto& band=shared_band_;
        selected->band.restore(band,uint32_t(width),decimate?rate/2:rate);
#else
        auto& band=selected->band;
#endif
        #if !defined(NEPTUN_RF_CAL_ROLE)
        if(scan&&(fast||!muted||source||solo||rate!=20000000u||
                  !bp::advance(slice,logical.stop)||selected->state.settings().mode!=ch::Mode::Manual)){
            fault_=true;return;
        }
        if(solo&&(!fast||!muted||source||rf.average)){
            fault_=true;return;
        }
        const unsigned blocks=solo?2:bp::visit_blocks(rf,fast);
#else
        const unsigned blocks=bp::visit_blocks(rf,fast);
#endif
#if defined(NEPTUN_RF_CAL_ROLE)
        auto acquire=[&](neptun_indicator::fractional_moments::Block& b){
            return acquire_finite(*selected,band,rf,rate,width,shift,decimate,rails,b,blocks);
        };
#else
        // M0 verifies applied RF readback and original age before authorizing
        // reuse. M4 independently checks geometry, source transaction,
        // channel uniqueness and its own clock. Never restamp cached data.
        const unsigned index=unsigned(selected-states_.get());
        const bool share=kind==3&&blocks==1;
        bt::Stamp measured{};
        auto acquire=[&](neptun_indicator::fractional_moments::Block& b){
            if(source){
                const auto now=stamp();
                if(!share||!geometry||cache_.rate!=rate||cache_.dc!=rf.dc||
                   cache_.group.source!=source||!now.qualified||
                   !neptun_rx::dma_inactive()||neptun_rx::ownership_fault||
                   !neptun_rx::disable_asserted()||LPC_SGPIO->CTRL_ENABLE||
                   !cache_.group.fresh(index,now.end_us,selected->state.settings().max_age_us)){
                    cache_.group.clear();return bt::Capture::NoData;
                }
                // One immutable DMA block. With rate/DC already matched,
                // zero translation, width and signed shift fully determine
                // the finite filter, decimation and warm-up. Only the input
                // to each channel's independent state machine is shared.
                const auto started=chTimeNow();
                bool ok=true;
                if(!offset_hz&&cache_.width==width&&cache_.shift==shift){
                    b=cache_.moments;
                    last_diag_=cache_.raw;
                    last_diag_.capture_ms=0;
                }else{
                    ok=measure_buffer(*selected,band,neptun_rx::samples,width,rate,shift,decimate,rails,b,offset_hz,&cache_.raw);
                }
                last_diag_.dsp_ms=uint32_t(chTimeNow()-started);
                last_diag_.coverage=diag::coverage(1,1);
                const auto ended=stamp();
                if(!ok||!ended.qualified||
                   !cache_.group.fresh(index,ended.end_us,selected->state.settings().max_age_us)){
                    cache_.group.clear();last_diag_={};return bt::Capture::NoData;
                }
                measured=cache_.stamp;cache_.group.mark(index);return bt::Capture::Complete;
            }
            cache_.group.clear();
            const auto result=acquire_finite(*selected,band,rf,rate,width,shift,decimate,rails,b,blocks,scan);
            if(result==bt::Capture::Complete){
                measured=stamp();
                if(share&&geometry&&measured.qualified&&!rails){
                    cache_.center=plan.center;cache_.rate=rate;cache_.dc=rf.dc;
                    cache_.group.oldest=measured.end_us;cache_.group.mark(index);
                    cache_.group.source=transaction_+1;
                    cache_.stamp=measured;cache_.raw=last_diag_;
                    cache_.width=width;cache_.shift=shift;cache_.moments=b;
                }
            }
            return result;
        };
#endif
#if defined(NEPTUN_RF_CAL_ROLE)
        bt::Context context{true,false,rate,&selected->pulse,&slice,decimate?rate/2:rate};
#else
        nf::Context context{true,rate,&selected->pulse,&slice,decimate?rate/2:rate};
        context.sound_mode=sound_mode;
        context.track_rise=fast;
        context.rise_offset_hz=offset_hz;
        // A fresh local pulse memory yields this visit's peak excess, not
        // the previous visit's held ACT. VisualFlash owns the UI history.
        nf::Pulse immediate{};
        if(fast){
            context.pulse=&immediate;
            if(rf.average){context.average=&selected->average;context.average_depth=bp::blocks(rf);}
        }
#endif
#if defined(NEPTUN_RF_CAL_ROLE)
        if(!bt::serve_accepted<true,neptun_indicator::fractional_moments::Block,true>(producer_,request,selected->state,sequence_,context,acquire,stamp)){
#else
        uint16_t tone_hz=0;
        if(!nf::serve_accepted(producer_,request,selected->state,sequence_,context,acquire,
                               [&](){return measured;},&tone_hz)){
#endif
            fault_=true;return;
        }
#if !defined(NEPTUN_RF_CAL_ROLE)
        last_diag_.dsp_ms=diag::tone_diag(last_diag_.dsp_ms,context.sound_mode,tone_hz);
        // Match the M0 cursor on an empty retirement after failed reuse.
        if(!source||last_diag_.rate)
#endif
            selected->cursor=bp::advance(slice,logical.stop);
        ++transaction_;
    }
    cfg::Window setup_{shared_memory.bb_data.data,sizeof(shared_memory.bb_data.data)};
    ipc::SharedWindow wire_{shared_memory.bb_data.data,sizeof(shared_memory.bb_data.data)};
    ipc::IndicatorProducer producer_{wire_};
    std::unique_ptr<Channel[]> states_{};
#if defined(NEPTUN_A09_SHARED_WORKSPACE)
    neptun_indicator::band_moments::Workspace shared_band_{};
#endif
    diag::Stats last_diag_{};
#if defined(NEPTUN_RF_CAL_ROLE)
    std::unique_ptr<NoiseScratch> noise_{};
#else
    struct IQSource {
        rc::ReuseWindow group{};
        uint64_t center{};
        uint32_t rate{};
        uint8_t dc{};
        bt::Stamp stamp{};
        diag::Stats raw{};
        uint32_t width{};
        int32_t shift{};
        neptun_indicator::fractional_moments::Block moments{};
    } cache_;
#endif
    uint64_t epoch_{},profile_{},sequence_{};
    uint32_t count_{},next_{},transaction_{};
    bool owns_{},configured_{},fault_{},audio_clock_{};
};
}
int main(){
    bool retired=false;
    {
        auto owner=std::unique_ptr<Processor>(new Processor());
        auto* processor=owner.get();
        EventDispatcher dispatcher{std::move(owner)};
        dispatcher.run();
        retired=processor->retire();
    }
    if(retired){ipc::shared_barrier();shared_memory.clear_baseband_ready();ipc::shared_barrier();}
    return 0;
}
