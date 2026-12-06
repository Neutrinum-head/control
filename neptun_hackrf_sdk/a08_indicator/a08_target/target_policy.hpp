// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../a08_3d/display_policy.hpp"
#include "compact_math.hpp"
// Local mirror of reference display_policy.hpp; only scalar math differs.
namespace neptun_indicator::target_policy {
using policy::Observation;
using policy::Response;
using policy::Relative;
using policy::CompareConfig;
using policy::CompareResult;
using policy::PeakConfig;
using policy::Peak;
using policy::usable;
using policy::valid;
inline double smooth(double old,double value,double dt,Response r) {
    return old+(value-old)*(-compact_math::expm1(-dt/(value>old?r.rise:r.fall)));
}

inline Relative relative(double value,double reference) {
    if(!std::isfinite(value)||value<=0||!std::isfinite(reference)||reference<=0)return {};
    return {true,10*(compact_math::log10(value)-compact_math::log10(reference))};
}
class AutoBackground {
public:
    void reset(){*this=AutoBackground{};}
    bool update(const Observation& o,Response r) {
        if(!usable(o)||!valid(r)||!o.qualified_background||o.rail_hit||o.power<=0||
           (generation_&&generation_!=o.generation))return false;
        power_=generation_?target_policy::smooth(power_,o.power,o.seconds,r):o.power;
        generation_=o.generation;return true;
    }
    Relative level(const Observation& o) const {
        if(!usable(o)||o.rail_hit||!generation_||o.generation!=generation_)return {};
        return target_policy::relative(o.power,power_);
    }
    double power() const{return power_;}
private:
    uint64_t generation_{};
    double power_{};
};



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
        const auto d=target_policy::relative(o.power,power_);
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
        peak_.value=o.activity+(peak_.value-o.activity)*compact_math::exp(-decay/c.release);
        return true;
    }
private:
    uint64_t generation_{};
    Peak peak_{};
};

}
