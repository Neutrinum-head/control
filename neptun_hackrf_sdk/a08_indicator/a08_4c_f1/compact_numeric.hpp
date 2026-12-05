// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Generic scalar numeric/presentation primitives, not device or audio drivers.
#include "../a08_4c/compact_view.hpp"
namespace neptun_indicator::numeric {
namespace pv=neptun_indicator::presentation;
struct Text {char data[8]{};};
inline Text format(pv::Db10 code){
    Text t{};
    if(!pv::finite(code)){
        const char* s=code==pv::zero_power?"ZERO":code==pv::below_range?"LOW":code==pv::above_range?"HIGH":"----";
        for(unsigned i=0;s[i];++i)t.data[i]=s[i];
        return t;
    }
    int32_t n=code;unsigned k=0;
    if(n<0){t.data[k++]='-';n=-n;}
    uint32_t whole=uint32_t(n)/10u;
    uint32_t divisor=1000;
    while(divisor>whole&&divisor>1)divisor/=10;
    while(divisor){t.data[k++]=char('0'+whole/divisor);whole%=divisor;divisor/=10;}
    t.data[k++]='.';t.data[k++]=char('0'+uint32_t(n)%10u);
    return t;
}
struct AudioOptions {uint16_t min_hz{},max_hz{};uint8_t volume_percent{},enabled{};};
inline bool audio_options(uint32_t lo,uint32_t hi,uint32_t volume,bool on,AudioOptions& out){
    if(!lo||hi<lo||hi>UINT16_MAX||volume>100)return false;
    out={uint16_t(lo),uint16_t(hi),uint8_t(volume),uint8_t(on)};return true;
}
struct Scalar {bool valid{};float value{};};
// Generic positive ratio: log difference avoids intermediate ratio underflow.
inline Scalar ratio_db(float value,float ref){
    if(!std::isfinite(value)||value<0.0f||!std::isfinite(ref)||ref<=0.0f)return {};
    if(value==0.0f)return {true,-std::numeric_limits<float>::infinity()};
    return {true,10.0f*(std::log10(value)-std::log10(ref))};
}
// Stable exponential interpolation on finite nonnegative laboratory scalars.
inline Scalar interpolate(float old,float target,float seconds,float tau){
    if(!std::isfinite(old)||old<0.0f||!std::isfinite(target)||target<0.0f||
       !std::isfinite(seconds)||seconds<0.0f||!std::isfinite(tau)||tau<=0.0f)return {};
    const float a=-std::expm1(-seconds/tau);
    // Convex combination avoids cancellation near the lower endpoint.
    const float value=(1.0f-a)*old+a*target;
    if(!std::isfinite(value))return {};
    return {true,value};
}
inline pv::Db10 decimal(Scalar s){
    if(!s.valid||std::isnan(s.value)||s.value==std::numeric_limits<float>::infinity())return pv::unavailable;
    if(s.value==-std::numeric_limits<float>::infinity())return pv::zero_power;
    if(s.value<-3277.0f)return pv::below_range;
    if(s.value>3277.0f)return pv::above_range;
    const float q=std::round(s.value*10.0f);
    if(q<float(pv::finite_min))return pv::below_range;
    if(q>float(pv::finite_max))return pv::above_range;
    return static_cast<pv::Db10>(q);
}
} // namespace neptun_indicator::numeric
