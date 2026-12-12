// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
namespace neptun_indicator::audio_service {
// Independent laboratory tone service. All calls are serialized by the sole
// processor owner. These acknowledgements come from the actual owner;
// they are not evidence of ownership, mute or quiescence by themselves.
struct Lease {
    bool tx_owned{};
    bool rx_unused{};
    bool codec_muted{};
    bool rate_acknowledged{};
};
enum class State:uint8_t { Idle, Silent, Tone, Stopping, Fault };
enum class Result:uint8_t { Ok, Rejected, HardwareFault };
constexpr bool valid_rate(uint32_t rate){
    return rate==12000u||rate==24000u||rate==48000u;
}
constexpr bool valid_tone(uint32_t hz,uint32_t rate){
    return valid_rate(rate)&&hz>0u&&hz<rate/2u;
}
constexpr bool allowed(Lease l){
    return l.tx_owned&&l.rx_unused&&l.codec_muted&&l.rate_acknowledged;
}
template<class Backend> class Service {
public:
    explicit Service(Backend& b):backend_(b){}
    Service(const Service&)=delete;
    Service& operator=(const Service&)=delete;
    State state()const{return state_;}
    uint32_t rate()const{return rate_;}
    Result begin(Lease l,uint32_t rate){
        if(state_!=State::Idle||!allowed(l)||!valid_rate(rate))return Result::Rejected;
        if(!backend_.begin())return fault();
        rate_=rate;state_=State::Silent;return Result::Ok;
    }
    Result tone(Lease l,uint32_t hz){
        if((state_!=State::Silent&&state_!=State::Tone)||!allowed(l)||!valid_tone(hz,rate_))return Result::Rejected;
        if(!backend_.tone(hz,rate_))return fault();
        state_=State::Tone;return Result::Ok;
    }
    Result silence(Lease l){
        if((state_!=State::Silent&&state_!=State::Tone)||!allowed(l))return Result::Rejected;
        if(!backend_.silence())return fault();
        state_=State::Silent;return Result::Ok;
    }
    // Stop requests disable TX only. A later independent physical idle
    // acknowledgement is needed before retiring the callback or reusing TX.
    Result stop(Lease l){
        if(state_==State::Idle||state_==State::Stopping||!allowed(l))return Result::Rejected;
        if(!backend_.stop())return fault();
        state_=State::Stopping;return Result::Ok;
    }
    Result release(Lease l,bool physical_quiet){
        if(state_!=State::Stopping||!allowed(l)||!physical_quiet)return Result::Rejected;
        if(!backend_.release())return fault();
        rate_=0;state_=State::Idle;return Result::Ok;
    }
private:
    Result fault(){state_=State::Fault;return Result::HardwareFault;}
    Backend& backend_;
    uint32_t rate_{};
    State state_{State::Idle};
};
class NativeBackend {
public:
    NativeBackend()=default;
    NativeBackend(const NativeBackend&)=delete;
    NativeBackend& operator=(const NativeBackend&)=delete;
    bool begin();
    bool tone(uint32_t hz,uint32_t rate);
    bool silence();
    bool stop();
    bool release();
private:
    bool claimed_{};
};
using NativeService=Service<NativeBackend>;
bool apply_native_command(NativeService& service,Lease lease,uint16_t hz);
} // namespace neptun_indicator::audio_service
