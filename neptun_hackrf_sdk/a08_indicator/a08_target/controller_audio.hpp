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
    const sc::ViewRecord& view()const{return received_.view;}
    uint16_t acknowledged_tone()const{return tone_;}
    bool begin(bool audio_requested){
        if(audio_requested&&!audio_.apply)return false;
        const uint8_t mask=gate::Image|gate::Transport|(audio_requested?gate::Audio:0);
        if(!gate_.begin(mask))return false;
        received_=ipc_display::empty_received();sequence_=0;tone_=0;pending_=false;
        sound_=false;last_now_=0;
        if(!client_.open(epoch())){gate_.fault();return false;}
        return true;
    }
    bool observe(gate::Report report){
        const bool ok=gate_.observe(report);
        if(!ok&&state()==gate::State::Fault){received_=ipc_display::empty_received();silence();}
        return ok;
    }
    bool submit(const wire::IndicatorRequest& request){
        if(!gate_.usable()||pending_||!wire::request_valid(request))return false;
        // Only the external lab owner can confirm applied radio settings.
        // Clear old result before starting a new transaction.
        if(!invalidate())return false;
        if(!client_.submit(request)){gate_.fault();return false;}
        request_=request;pending_=true;return true;
    }
    NEPTUN_CTL_SHARED bool collect(bool transport_done,ipc_display::Timing timing,uint64_t now_us,uint64_t max_age_us){
        if(!gate_.usable()||!pending_)return false;
        if(!transport_done)return reject(true);
        pending_=false;
        wire::IndicatorResult r{};
        auto status=wire::Status::Fault;
        const bool ok=client_.collect(true,r,status);
        if(!ok)return reject(true);
        if(!timing.qualified||!max_age_us||now_us<last_now_||
           timing.end_us>now_us||now_us-timing.end_us>max_age_us){
            return reject(false);
        }
        last_now_=now_us;
        const auto outcome=ipc_display::map(ok,status,r,request_.profile,request_.channel,
            epoch(),sequence_,timing,received_);
        if(outcome!=ipc_display::Outcome::Ready)return reject(false);
        sequence_=r.sequence;
        return update_sound();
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
        const auto& v=received_.view;
        if(v.quality==channel::Quality::Fresh&&
            (!max_age_us||now_us<v.record.identity.end_us||now_us-v.record.identity.end_us>max_age_us))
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
    NEPTUN_CTL_SHARED bool reject(bool fault){
        if(fault)gate_.fault();
        invalidate();return false;
    }
    bool silence(){return command(0);}
    NEPTUN_CTL_SHARED bool invalidate(){received_=ipc_display::empty_received();return silence();}
    NEPTUN_CTL_SHARED bool update_sound(){
        const auto& v=received_.view;
        const uint16_t hz=sound_&&v.quality==channel::Quality::Fresh&&
            (v.extra&sc::ToneValid)?v.tone_hz:0;
        return command(hz);
    }
    NEPTUN_CTL_SHARED bool command(uint16_t hz){
        if(hz==tone_)return true;
        if(!audio_.apply||!audio_.apply(audio_.context,hz)){
            gate_.fault();received_=ipc_display::empty_received();return false;
        }
        tone_=hz;return true;
    }
    wire::IndicatorClient client_;
    AudioPort audio_;
    gate::Gate gate_;
    wire::IndicatorRequest request_{};
    ipc_display::Received received_{ipc_display::empty_received()};
    uint64_t sequence_{},last_now_{};
    uint16_t tone_{};
    bool pending_{},sound_{};
};
#undef NEPTUN_CTL_SHARED
}
