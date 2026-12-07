// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "settings_validation.hpp"
#include "../a08_4c_f1/compact_numeric.hpp"
namespace neptun_indicator::scale_calibration {
namespace pv=neptun_indicator::presentation;
constexpr uint8_t required=32;
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline double high(const Scale& s){return s.low+s.step*s.segments;}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool bounds(Scale& s,double lo,double hi){
    if(!std::isfinite(lo)||!std::isfinite(hi)||lo<-120||hi>3||s.segments!=60)return false;
    const double span=hi-lo;
    if(span<1)return false;
    s.low=lo;s.step=span/60.0;return true;
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool apply_base(Scale& s,int16_t code){
    return bounds(s,std::max<double>(-120,0.1*code+1),std::min<double>(0,high(s)));
}
// Explicitly accepted only after user-confirmed terminated run. Max of
// consecutive observed blocks, not a claimed universal receiver noise floor.
struct Noise {
    int16_t avg{},act{};
    uint8_t count{};
    void reset(){count=0;}
#if defined(__ARM_ARCH_6M__)
    __attribute__((noipa))
#endif
    void observe(int16_t a,int16_t b,bool valid){
        if(!valid||!pv::finite(a)||!pv::finite(b)){reset();return;}
        if(!count||a>avg)avg=a;
        if(!count||b>act)act=b;
        if(count<required)++count;
    }
    bool ready()const{return count>=required;}
#if defined(__ARM_ARCH_6M__)
    __attribute__((noipa))
#endif
    bool apply(channel::Settings& s)const{
        if(!ready()||s.mode!=channel::Mode::Manual)return false;
        auto a=s.avg_scale,b=s.act_scale;
        if(!apply_base(a,avg)||!apply_base(b,act))return false;
        s.avg_scale=a;s.act_scale=b;return true;
    }
};
}
