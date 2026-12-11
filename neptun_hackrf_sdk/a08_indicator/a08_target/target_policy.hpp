// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../a08_3d/display_policy.hpp"
#include "compact_math.hpp"
#include "settings_validation.hpp"
// Local mirror of reference display_policy.hpp; only scalar math differs.
namespace neptun_indicator::target_policy {
using policy::Observation;
using policy::Response;
using policy::Relative;
using policy::CompareConfig;
using policy::CompareResult;
using policy::PeakConfig;
using policy::Peak;
// Nonnegative finite IEEE 754 numbers have ordered unsigned encodings.
// Treat -0 as zero explicitly; reject all NaNs, infinities and negatives.
#if defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline bool bounded_nonnegative(double x,uint64_t upper){
    const uint64_t u=compact_math::bits(x);
    return u<=upper||u==0x8000000000000000ULL;
}
#if defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline bool usable(const Observation& o){
    return o.valid&&o.generation&&settings_validation::positive(o.seconds)&&
        bounded_nonnegative(o.power,0x40e0000000000000ULL)&&
        bounded_nonnegative(o.activity,0x4066c00000000000ULL);
}
// Reuse exact scalar classifiers for each policy configuration.
inline bool valid(Response r){return settings_validation::pair(r.rise,r.fall);}
inline bool valid(PeakConfig c){return settings_validation::nonnegative(c.hold)&&settings_validation::positive(c.release);}
inline bool valid(CompareConfig c){return settings_validation::positive(c.threshold_db)&&
    settings_validation::nonnegative(c.hysteresis_db)&&c.hysteresis_db<c.threshold_db;}
inline double smooth(double old,double value,double dt,Response r) {
    return compact_math::follow(old,value,dt,{r.rise,r.fall});
}

#if defined(NEPTUN_A09_HARMONY) && defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline Relative relative(double value,double reference) {
    if(!settings_validation::pair(value,reference))return {};
    return {true,10*(compact_math::log10(value)-compact_math::log10(reference))};
}
#if defined(NEPTUN_A09_LOG_PAIR)
// Caller supplies the exact log10(value) from the same admitted observation.
inline Relative relative_prelogged(double value,double reference,double value_log10){
    if(!settings_validation::pair(value,reference))return {};
    return {true,10*(value_log10-compact_math::log10(reference))};
}
#endif
class AutoBackground {
public:
    void reset(){*this=AutoBackground{};}
    bool update(const Observation& o,Response r) {
        if(!target_policy::valid(r))return false;
        return update_configured(o,r,target_policy::usable(o)&&!o.rail_hit);
    }
    // Caller has validated settings and the identical observation once.
#if defined(__GNUC__) && !defined(__clang__)
    __attribute__((noipa))
#endif
    bool update_configured(const Observation& o,const Response& r,bool usable_observation) {
        if(!usable_observation||!o.qualified_background||o.power<=0||
           (generation_&&generation_!=o.generation))return false;
        power_=generation_?target_policy::smooth(power_,o.power,o.seconds,r):o.power;
        generation_=o.generation;return true;
    }
    Relative level(const Observation& o) const {
        if(!target_policy::usable(o)||o.rail_hit||!generation_||o.generation!=generation_)return {};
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
        return learn_configured(o,target_policy::usable(o)&&!o.rail_hit);
    }
#if defined(__GNUC__) && !defined(__clang__)
    __attribute__((noipa))
#endif
    bool learn_configured(const Observation& o,bool usable_observation) {
        if(frozen_||!usable_observation||!o.qualified_background||
           (generation_&&generation_!=o.generation))return false;
        const double total=seconds_+o.seconds;
        if(!std::isfinite(total))return false;
        power_+=(o.power-power_)*(o.seconds/total);
        seconds_=total;generation_=o.generation;return true;
    }
    bool freeze(){if(!generation_||power_<=0)return false;frozen_=true;return true;}
    void missing(){previous_={};}
    CompareResult compare(const Observation& o,CompareConfig c) {
        if(!target_policy::valid(c))return {};
        return compare_configured(o,c,target_policy::usable(o)&&!o.rail_hit);
    }
#if defined(__GNUC__) && !defined(__clang__)
    __attribute__((noipa))
#endif
    CompareResult compare_configured(const Observation& o,const CompareConfig& c,bool usable_observation
#if defined(NEPTUN_A09_LOG_PAIR)
                                    ,const double* value_log10=nullptr
#endif
                                    ) {
        if(!usable_observation||!frozen_||o.generation!=generation_) {
            missing();return {};
        }
#if defined(NEPTUN_A09_LOG_PAIR)
        const auto d=value_log10?target_policy::relative_prelogged(o.power,power_,*value_log10):
            target_policy::relative(o.power,power_);
#else
        const auto d=target_policy::relative(o.power,power_);
#endif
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
    // The serialized finite path has already validated PeakConfig and
    // rejects contiguous input. No release calculation for an isolated block.
    bool update_finite_configured(const Observation& o,const PeakConfig& c){
        return update_finite_prechecked(o,c,target_policy::usable(o)&&!o.rail_hit);
    }
    bool update_finite_prechecked(const Observation& o,const PeakConfig& c,bool usable_observation){
        if(!usable_observation){missing();return false;}
        peak_={true,o.activity,c.hold};generation_=o.generation;return true;
    }
    bool update(const Observation& o,PeakConfig c) {
        if(!target_policy::valid(c))return false;
        if(!target_policy::usable(o)||o.rail_hit){missing();return false;}
        if(!peak_.valid||!o.contiguous||o.generation!=generation_||o.activity>=peak_.value){
            peak_={true,o.activity,c.hold};generation_=o.generation;return true;
        }
        const double held=o.seconds<peak_.remaining?o.seconds:peak_.remaining;
        peak_.remaining-=held;
        const double decay=o.seconds-held;
        peak_.value=compact_math::decay_toward(o.activity,peak_.value,decay,c.release);
        return true;
    }
private:
    uint64_t generation_{};
    Peak peak_{};
};

}
