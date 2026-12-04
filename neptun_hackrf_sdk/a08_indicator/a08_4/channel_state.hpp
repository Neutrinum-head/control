// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// HOST integration of already-separated synthetic laboratory measurements.
// Serialized caller; no tuning, scheduling, IPC, hardware, files or allocation.
#include "../../neptun_core/frequency_range.hpp"
#include "../a08_3/block_moments.hpp"
#include "../a08_3d/display_policy.hpp"

namespace neptun_indicator::channel {
namespace bm=neptun_indicator::bounded;
namespace pol=neptun_indicator::policy;
enum class Mode { Manual, Auto, Guard };
enum class Quality { Unconfigured, Stopped, Disabled, Waiting, Fresh, Stale, Invalid, Rail, ClockFault };
enum class Publish { Accepted, Rejected, InvalidMeasurement };
struct Settings {
    uint64_t profile_generation{},id{};
    neptun_core::FrequencyRange range{};
    uint64_t max_age_us{};
    Mode mode{Mode::Manual};
    Config response{};
    pol::Response background{2,0.5};
    pol::CompareConfig comparison{6,1};
    pol::PeakConfig peak{0.05,0.1};
    Scale avg_scale{-60,1,0.5,60},act_scale{-60,1,0.5,60};
    bool audio{};
    ToneConfig tone_scale{-60,0,300,2500,-60};
};
inline bool valid(const Settings& s,neptun_core::Hz lo,neptun_core::Hz hi) {
    return s.profile_generation&&s.id&&s.max_age_us&&
        neptun_core::valid_range(s.range,lo,hi)&&
        (s.mode==Mode::Manual||s.mode==Mode::Auto||s.mode==Mode::Guard)&&
        neptun_indicator::valid(s.response.avg)&&neptun_indicator::valid(s.response.act)&&
        pol::valid(s.background)&&pol::valid(s.comparison)&&pol::valid(s.peak)&&
        neptun_indicator::valid(s.avg_scale)&&neptun_indicator::valid(s.act_scale)&&
        std::isfinite(s.tone_scale.low)&&std::isfinite(s.tone_scale.high)&&
        s.tone_scale.high>s.tone_scale.low&&std::isfinite(s.tone_scale.high-s.tone_scale.low)&&
        std::isfinite(s.tone_scale.min_hz)&&std::isfinite(s.tone_scale.max_hz)&&
        s.tone_scale.min_hz>0&&s.tone_scale.max_hz>=s.tone_scale.min_hz&&
        std::isfinite(s.tone_scale.squelch);
}
struct Ticket {uint64_t profile_generation{},id{},epoch{};};
struct Measurement {
    Ticket ticket{};
    uint64_t sequence{},end_us{};
    double observed_seconds{};
    bool contiguous{},qualified_background{};
    bm::Block moments{};
};
struct Snapshot {
    Quality quality{Quality::Unconfigured};
    bool continuous{},background_ready{},guard_frozen{};
    uint64_t sequence{},end_us{};
    Level avg{},act{},display_avg{};
    Bar avg_bar{},act_bar{};
    Tone level_tone{};
    pol::CompareResult comparison{};
};
class State {
public:
    bool configure(const Settings& s,neptun_core::Hz lo,neptun_core::Hz hi) {
        if(!valid(s,lo,hi)||!can_advance())return false;
        settings_=s;configured_=true;++epoch_;config_generation_=epoch_;
        background_.reset();reference_.reset();learning_=false;
        clear_observation();return true;
    }
    bool configured() const{return configured_;}
    const Settings& settings() const{return settings_;}
    bool enabled() const{return enabled_;}
    bool running() const{return running_;}
    bool can_set_running(bool on) const {
        return !on||(configured_&&(running_||can_advance()));
    }
    bool set_running(bool on) {
        if(!can_set_running(on))return false;
        if(running_!=on){
            running_=on;if(can_advance())++epoch_;
            learning_=false;clear_observation();
        }
        return true;
    }
    bool set_enabled(bool on) {
        if(on&&(!configured_||(!enabled_&&!can_advance())))return false;
        if(enabled_!=on){
            enabled_=on;if(can_advance())++epoch_;
            learning_=false;clear_observation();
        }
        return true;
    }
    Ticket ticket() const {
        if(!configured_||!enabled_||!running_)return {};
        return {settings_.profile_generation,settings_.id,epoch_};
    }
    bool begin_reference() {
        if(!ticket().epoch||settings_.mode!=Mode::Guard)return false;
        reference_.reset();learning_=true;
        last_.guard_frozen=false;last_.comparison={};return true;
    }
    bool freeze_reference() {
        if(!learning_||!reference_.freeze())return false;
        learning_=false;last_.guard_frozen=true;last_.comparison={};return true;
    }
    Publish accept(const Measurement& m) {
        const auto t=ticket();
        if(!t.epoch||m.ticket.epoch!=t.epoch||m.ticket.id!=t.id||
           m.ticket.profile_generation!=t.profile_generation||!m.sequence||
           m.sequence<=sequence_||(sequence_&&m.end_us<end_us_))return Publish::Rejected;
        const bool continuous=last_.quality==Quality::Fresh&&m.contiguous&&
            m.sequence-sequence_==1&&m.end_us-end_us_<=settings_.max_age_us;
        sequence_=m.sequence;end_us_=m.end_us;
        uint64_t variance=0;
        if(!std::isfinite(m.observed_seconds)||m.observed_seconds<=0||
           !bm::variance_numerator(m.moments,variance)){
            invalidate(Quality::Invalid);return Publish::InvalidMeasurement;
        }
        if(m.moments.rail_count){invalidate(Quality::Rail);return Publish::InvalidMeasurement;}
        const double n=m.moments.count;
        const double raw=double(m.moments.sum_power)/n;
        const double envelope=double(m.moments.sum_q4)/(16*n);
        const double sd=std::sqrt(double(variance))/(16*n);
        const double change=continuous?std::abs(envelope-previous_envelope_):0;
        const double activity=std::max(sd,change);
        avg_=continuous?follow(avg_,raw,m.observed_seconds,settings_.response.avg):raw;
        act_=continuous?follow(act_,activity,m.observed_seconds,settings_.response.act):activity;
        previous_envelope_=envelope;
        pol::Observation o{config_generation_,m.observed_seconds,raw,act_,true,continuous,m.qualified_background,false};
        peak_.update(o,settings_.peak);
        if(settings_.mode==Mode::Auto)background_.update(o,settings_.background);
        if(settings_.mode==Mode::Guard&&learning_)reference_.learn(o);
        Snapshot next{};
        next.quality=Quality::Fresh;next.continuous=continuous;
        next.sequence=sequence_;next.end_us=end_us_;
        next.background_ready=background_.power()>0;
        next.guard_frozen=reference_.frozen();
        next.avg=dbfs(avg_);next.act=dbfs(peak_.value().value*peak_.value().value);
        next.display_avg=next.avg;
        if(settings_.mode==Mode::Auto) {
            // Relative scale is not silently substituted before learning.
            next.display_avg={};
            if(next.background_ready){
                if(avg_==0)next.display_avg=dbfs(0);
                else {const auto rel=pol::relative(avg_,background_.power());next.display_avg={rel.valid,rel.db};}
            }
        }
        if(settings_.mode==Mode::Guard)next.comparison=reference_.compare(o,settings_.comparison);
        next.avg_bar=led(next.display_avg,settings_.avg_scale,continuous?last_.avg_bar:Bar{});
        next.act_bar=led(next.act,settings_.act_scale,continuous?last_.act_bar:Bar{});
        if(settings_.audio)next.level_tone=tone(next.display_avg,settings_.tone_scale);
        last_=next;return Publish::Accepted;
    }
    Snapshot snapshot(uint64_t now_us) const {
        if(!configured_)return {};
        if(!running_)return unavailable(Quality::Stopped);
        if(!enabled_)return unavailable(Quality::Disabled);
        if(!sequence_)return unavailable(Quality::Waiting);
        if(now_us<end_us_)return unavailable(Quality::ClockFault);
        if(now_us-end_us_>settings_.max_age_us)return unavailable(Quality::Stale);
        return last_;
    }
private:
    bool can_advance() const{return epoch_!=UINT64_MAX;}
    Snapshot unavailable(Quality q) const {
        Snapshot s{};s.quality=q;s.sequence=sequence_;s.end_us=end_us_;
        s.background_ready=background_.power()>0;s.guard_frozen=reference_.frozen();return s;
    }
    void invalidate(Quality q) {
        avg_=0;act_=0;previous_envelope_=0;peak_.missing();reference_.missing();
        last_=unavailable(q);
    }
    void clear_observation(){sequence_=0;end_us_=0;invalidate(Quality::Waiting);}
    Settings settings_{};
    uint64_t epoch_{},config_generation_{},sequence_{},end_us_{};
    bool configured_{},enabled_{true},running_{},learning_{};
    double avg_{},act_{},previous_envelope_{};
    pol::AutoBackground background_{};
    pol::FrozenReference reference_{};
    pol::DisplayPeak peak_{};
    Snapshot last_{};
};
// Caller-owned array with stable object lifetimes and unique profile generation.
// No fixed application channel cap. START validates entire profile;
// STOP always invalidates all channel tickets, even with bad settings.
inline bool set_profile_running(State* channels,size_t n,bool on) {
    if(!channels||!n)return false;
    if(!on){
        for(size_t i=0;i<n;++i)channels[i].set_running(false);
        return true;
    }
    for(size_t i=0;i<n;++i){
        if(!channels[i].can_set_running(on)||
           channels[i].settings().profile_generation!=channels[0].settings().profile_generation)return false;
        for(size_t j=0;j<i;++j)
            if(channels[i].settings().id==channels[j].settings().id)return false;
    }
    for(size_t i=0;i<n;++i)channels[i].set_running(on);
    return true;
}
} // namespace neptun_indicator::channel
