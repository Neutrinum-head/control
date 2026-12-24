// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ipc_display.hpp"
#include "session_gate.hpp"
#include "audio_service.hpp"

namespace neptun_indicator::controller_audio {
namespace wire=neptun_ipc;
namespace gate=session_gate;
namespace aud=audio_service;
namespace sc=neptun_indicator::screen;
namespace cr=neptun_indicator::channel_readout;
#if defined(__ARM_ARCH_6M__)
#define NEPTUN_CTL_SHARED __attribute__((noipa))
#else
#define NEPTUN_CTL_SHARED
#endif
// One serialized, cable-fed bench transaction owner. A nonzero command is
// a local test tone; zero is silence. The callback returns true ONLY when
// the owner has accepted the command. It is not a physical drain report.
struct AudioPort {
    void* context{};
    bool (*apply)(void*,uint16_t){};
};
// Same service is used by mock and native M4 implementations. An actual
// owner must establish the codec mute/rate/ownership lease first.
template<class Service>
bool apply_tone(Service& service,aud::Lease lease,uint16_t hz){
    if(hz)return service.tone(lease,hz)==aud::Result::Ok;
    return service.silence(lease)==aud::Result::Ok;
}
#if !defined(NEPTUN_RF_CAL_ROLE)
struct GuardState { uint8_t level{}; bool active{}; };
inline constexpr uint16_t alarm_hz=3000; // existing finite 10 ms beep, above default SND range
constexpr __attribute__((always_inline)) uint8_t alarm_threshold(uint8_t guard,bool previous){
    return uint8_t(guard-(previous&&uint8_t(guard-2)<59));
}
constexpr __attribute__((always_inline)) bool alarm_latched(uint8_t guard,bool ack,bool gain_changed){
    return ack&&!gain_changed&&guard;
}
constexpr __attribute__((always_inline)) bool alarm_crossed(const presentation::Row& r,uint8_t threshold){
    return uint8_t(threshold-1)<60&&
        (((r.flags&presentation::PrimaryBar)&&r.primary_count>=threshold)||
         ((r.flags&presentation::SecondaryBar)&&r.secondary_count>=threshold));
}
#endif
class Controller {
public:
    explicit Controller(wire::SharedWindow& window,AudioPort audio)
        :client_(window),audio_(audio){}
    Controller(const Controller&)=delete;
    Controller& operator=(const Controller&)=delete;
    gate::State state()const{return gate_.state();}
    uint64_t epoch()const{return gate_.epoch();}
    wire::Identity transaction_identity()const{return client_.identity();}
    bool editable()const{return gate_.editable();}
    bool pending()const{return pending_;}
    const cr::Record& view()const{return received_;}
    uint16_t acknowledged_tone()const{return tone_;}
    bool begin(bool audio_requested){
        if(audio_requested&&!audio_.apply)return false;
        const uint8_t mask=gate::Image|gate::Transport|(audio_requested?gate::Audio:0);
        if(!gate_.begin(mask))return false;
        received_=cr::empty();sequence_=0;tone_=0;pending_=false;
        sound_=false;last_now_=0;
#if !defined(NEPTUN_RF_CAL_ROLE)
        guard_=0;
#endif
        if(!client_.open(epoch())){gate_.fault();return false;}
        return true;
    }
    bool observe(gate::Report report){
        const bool ok=gate_.observe(report);
        if(!ok&&state()==gate::State::Fault){received_=cr::empty();silence();}
        return ok;
    }
    bool submit(const wire::IndicatorRequest& request){
        if(!gate_.usable()||pending_||!wire::request_valid(request))return false;
        // Only the external lab owner can confirm applied radio settings.
        // Clear old result before starting a new transaction.
        if(!invalidate())return false;
        if(!client_.submit(request)){gate_.fault();return false;}
        expected_profile_=request.profile;expected_channel_=request.channel;pending_=true;return true;
    }
    NEPTUN_CTL_SHARED bool collect(bool transport_done,ipc_display::Timing timing,uint64_t now_us,uint64_t max_age_us
#if !defined(NEPTUN_RF_CAL_ROLE)
        ,GuardState* guard=nullptr
#endif
        ){
        if(!gate_.usable()||!pending_)return false;
#if !defined(NEPTUN_RF_CAL_ROLE)
        // The native owner supplies only the published channel; discarded
        // requests have no borrowed state. Clear previous on invalid result.
        const uint8_t threshold=guard?alarm_threshold(guard->level,guard->active):0;
        if(guard)guard->active=false;
#endif
        if(!transport_done){gate_.fault();invalidate();return false;}
        pending_=false;
        wire::IndicatorResult r{};
        auto status=wire::Status::Fault;
        const bool ok=client_.collect(true,r,status);
        if(!ok){gate_.fault();invalidate();return false;}
        if(!timing.qualified||!max_age_us||now_us<last_now_||
           timing.end_us>now_us||now_us-timing.end_us>max_age_us){
            invalidate();return false;
        }
        last_now_=now_us;
        // Pinned client.collect has already unpacked and validated the
        // local result for Complete. The private adapter retains all
        // independent application checks; invalidate on every other outcome.
#if defined(NEPTUN_A09_CHECKED_IPC)
        const auto outcome=ipc_display::detail::map_payload<true>(status,r,expected_profile_,expected_channel_,
            epoch(),sequence_,timing,received_);
#else
        const auto outcome=ipc_display::map_compact(ok,status,r,expected_profile_,expected_channel_,
            epoch(),sequence_,timing,received_);
#endif
        if(outcome!=ipc_display::Outcome::Ready){invalidate();return false;}
        sequence_=r.sequence;
#if !defined(NEPTUN_RF_CAL_ROLE)
        guard_=threshold;
        const bool accepted=update_sound();
        if(guard)guard->active=alarm_latched(guard->level,accepted&&tone_,false);
        return accepted;
#else
        return update_sound();
#endif
    }
    bool pending_sound(bool enabled){
        if(!gate_.usable()||!pending_||tone_||
           (enabled&&!(gate_.requested()&gate::Audio)))return false;
        sound_=enabled;return true;
    }
    NEPTUN_CTL_SHARED bool sound(bool enabled){
        if(!gate_.usable())return false;
        if(enabled&&!(gate_.requested()&gate::Audio))return false;
        sound_=enabled;return update_sound();
    }
    bool expire(uint64_t now_us,uint64_t max_age_us){
        if(!gate_.usable())return false;
        if(now_us<last_now_){gate_.fault();invalidate();return false;}
        last_now_=now_us;
        const auto& v=received_;
        if(v.quality()==channel::Quality::Fresh&&
            (!max_age_us||now_us<v.end_us||now_us-v.end_us>max_age_us))
            return invalidate();
        return true;
    }
    bool stop(){
        if(!gate_.stop())return false;
        sound_=false;return invalidate();
    }
    bool close(){
        // A client with uncertain or pending completion cannot be silently
        // reset. An independent owner must retire the image/window.
        if(pending_||client_.state()!=wire::State::Ready||tone_)return false;
        if(!gate_.close())return false;
        return client_.close(true);
    }
private:
    bool silence(){return command(0);}
    NEPTUN_CTL_SHARED bool invalidate(){received_=cr::empty();return silence();}
    NEPTUN_CTL_SHARED bool update_sound(){
        const auto& v=received_;
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(!sound_||v.quality()!=channel::Quality::Fresh)return command(0);
        if(guard_)return command(alarm_crossed(v.row,guard_)?alarm_hz:0);
        const uint16_t hz=(v.extra&sc::ToneValid)?v.tone_hz:0;
#else
        const uint16_t hz=sound_&&v.quality()==channel::Quality::Fresh&&
            (v.extra&sc::ToneValid)?v.tone_hz:0;
#endif
        return command(hz);
    }
    NEPTUN_CTL_SHARED bool command(uint16_t hz){
        if(hz==tone_)return true;
        if(!audio_.apply||!audio_.apply(audio_.context,hz)){
            gate_.fault();received_=cr::empty();return false;
        }
        tone_=hz;return true;
    }
    wire::IndicatorClient client_;
    AudioPort audio_;
    gate::Gate gate_;
    // CORE client owns the complete request. Only independent application
    // identity checks need these two expected IDs; frequency range is not
    // duplicated. Preserve separate transport-pending and lease state.
    uint64_t expected_profile_{},expected_channel_{};
    cr::Record received_{cr::empty()};
    uint64_t sequence_{},last_now_{};
    uint16_t tone_{};
    bool pending_{},sound_{};
#if !defined(NEPTUN_RF_CAL_ROLE)
    uint8_t guard_{};
#endif
};
#undef NEPTUN_CTL_SHARED
}
