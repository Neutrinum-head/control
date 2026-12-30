// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// HOST reference display policy for qualified scalar laboratory observations.
// No hardware, RF selection, protocol inference, or persistent state.
#include <cmath>
#include <cstdint>

namespace neptun_indicator::policy {
constexpr double max_power=32768;
constexpr double max_amplitude=182;
struct Observation {
    uint64_t generation{};
    double seconds{},power{},activity{};
    bool valid{},contiguous{},qualified_background{},rail_hit{};
};
inline bool usable(const Observation& o) {
    return o.valid && o.generation && std::isfinite(o.seconds)&&o.seconds>0 &&
        std::isfinite(o.power)&&o.power>=0&&o.power<=max_power &&
        std::isfinite(o.activity)&&o.activity>=0&&o.activity<=max_amplitude;
}
struct Response {double rise{},fall{};};
inline bool valid(Response r) {
    return std::isfinite(r.rise)&&r.rise>0&&std::isfinite(r.fall)&&r.fall>0;
}
inline double smooth(double old,double value,double dt,Response r) {
    return old+(value-old)*(-std::expm1(-dt/(value>old?r.rise:r.fall)));
}
struct Relative {bool valid{};double db{};};
inline Relative relative(double value,double reference) {
    if(!std::isfinite(value)||value<=0||!std::isfinite(reference)||reference<=0)return {};
    return {true,10*(std::log10(value)-std::log10(reference))};
}
class AutoBackground {
public:
    void reset(){*this=AutoBackground{};}
    bool update(const Observation& o,Response r) {
        if(!usable(o)||!valid(r)||!o.qualified_background||o.rail_hit||o.power<=0||
           (generation_&&generation_!=o.generation))return false;
        power_=generation_?smooth(power_,o.power,o.seconds,r):o.power;
        generation_=o.generation;return true;
    }
    Relative level(const Observation& o) const {
        if(!usable(o)||o.rail_hit||!generation_||o.generation!=generation_)return {};
        return relative(o.power,power_);
    }
    double power() const{return power_;}
private:
    uint64_t generation_{};
    double power_{};
};
struct CompareConfig {double threshold_db{},hysteresis_db{};};
inline bool valid(CompareConfig c) {
    return std::isfinite(c.threshold_db)&&c.threshold_db>0&&
        std::isfinite(c.hysteresis_db)&&c.hysteresis_db>=0&&c.hysteresis_db<c.threshold_db;
}
struct CompareResult {bool valid{},outside{};double delta_db{};};
class FrozenReference {
public:
    void reset(){*this=FrozenReference{};}
    bool learn(const Observation& o) {
        if(frozen_||!usable(o)||!o.qualified_background||o.rail_hit||
           (generation_&&generation_!=o.generation))return false;
        const double total=seconds_+o.seconds;
        if(!std::isfinite(total))return false;
        power_+=(o.power-power_)*(o.seconds/total);
        seconds_=total;generation_=o.generation;return true;
    }
    bool freeze(){if(!generation_||power_<=0)return false;frozen_=true;return true;}
    void missing(){previous_={};}
    CompareResult compare(const Observation& o,CompareConfig c) {
        if(!valid(c))return {};
        if(!usable(o)||o.rail_hit||!frozen_||o.generation!=generation_) {
            missing();return {};
        }
        const auto d=relative(o.power,power_);
        if(!d.valid){missing();return {};}
        const bool prior=o.contiguous&&previous_.valid&&previous_.outside;
        const double magnitude=std::abs(d.db);
        previous_={true,prior?magnitude>c.threshold_db-c.hysteresis_db:magnitude>=c.threshold_db,d.db};
        return previous_;
    }
    double power() const{return power_;}
    bool frozen() const{return frozen_;}
private:
    uint64_t generation_{};
    double power_{},seconds_{};
    bool frozen_{};
    CompareResult previous_{};
};
struct PeakConfig {double hold{},release{};};
inline bool valid(PeakConfig c) {
    return std::isfinite(c.hold)&&c.hold>=0&&std::isfinite(c.release)&&c.release>0;
}
struct Peak {bool valid{};double value{},remaining{};};
class DisplayPeak {
public:
    void reset(){*this=DisplayPeak{};}
    void missing(){reset();}
    Peak value() const{return peak_;}
    bool update(const Observation& o,PeakConfig c) {
        if(!valid(c))return false;
        if(!usable(o)||o.rail_hit){missing();return false;}
        if(!peak_.valid||!o.contiguous||o.generation!=generation_||o.activity>=peak_.value){
            peak_={true,o.activity,c.hold};generation_=o.generation;return true;
        }
        const double held=o.seconds<peak_.remaining?o.seconds:peak_.remaining;
        peak_.remaining-=held;
        const double decay=o.seconds-held;
        peak_.value=o.activity+(peak_.value-o.activity)*std::exp(-decay/c.release);
        return true;
    }
private:
    uint64_t generation_{};
    Peak peak_{};
};
} // namespace neptun_indicator::policy
