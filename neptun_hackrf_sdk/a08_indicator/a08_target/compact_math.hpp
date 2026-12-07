// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include "../indicator_math.hpp"
// Target-local binary64 scalar functions. No libm symbol replacement.
namespace neptun_indicator::compact_math {
static_assert(sizeof(double)==8&&std::numeric_limits<double>::is_iec559,"binary64 required");
#if defined(__ARM_ARCH_7EM__)
#define NEPTUN_MATH_SHARED __attribute__((noipa))
#else
#define NEPTUN_MATH_SHARED
#endif
inline uint64_t bits(double x){uint64_t u;std::memcpy(&u,&x,8);return u;}
inline double number(uint64_t u){double x;std::memcpy(&x,&u,8);return x;}
inline double pow2(int k){return number(uint64_t(k+1023)<<52);}
// Preserve the binary64 Horner order, including the innermost sum.
// One loop replaces two unrolled polynomial bodies on Cortex-M4.
NEPTUN_MATH_SHARED inline double horner(double x,double tail,const double* coefficients,unsigned count){
    for(unsigned i=0;i<count;++i)tail=coefficients[i]+x*tail;
    return tail;
}
NEPTUN_MATH_SHARED inline double exp_tail(double r){
    static constexpr double coefficients[]={1.0/3628800,1.0/362880,1.0/40320,1.0/5040,1.0/720,1.0/120,1.0/24,1.0/6,1.0/2,1.0};
    return r*horner(r,1.0/39916800+r/479001600,coefficients,sizeof coefficients/sizeof *coefficients);
}
NEPTUN_MATH_SHARED inline double exp(double x){
    if(std::isnan(x))return x;
    if(x>709.782712893384)return std::numeric_limits<double>::infinity();
    if(x< -745.1332191019411)return 0;
    const int k=int(x*1.4426950408889634074+(x>=0?0.5:-0.5));
    const double r=(x-k*0.69314718036912381649)-k*1.90821492927058770002e-10;
    const double y=1+exp_tail(r);
    if(k>1023)return (y*2)*pow2(1023);
    if(k< -1022)return (y*pow2(k+54))*0x1p-54;
    return y*pow2(k);
}
NEPTUN_MATH_SHARED inline double expm1(double x){
    if(x>=-0.34657359027997265&&x<=0.34657359027997265)return exp_tail(x);
    return compact_math::exp(x)-1;
}
NEPTUN_MATH_SHARED inline double log(double x){
    if(x==0)return -std::numeric_limits<double>::infinity();
    if(x<0)return std::numeric_limits<double>::quiet_NaN();
    if(!std::isfinite(x))return x;
    uint64_t u=bits(x);int e=int((u>>52)&2047)-1023;
    if(e==-1023){u=bits(x*0x1p54);e=int((u>>52)&2047)-1023-54;}
    double m=number((u&0x000fffffffffffffULL)|0x3ff0000000000000ULL);
    if(m>1.4142135623730950488){m*=0.5;++e;}
    const double t=(m-1)/(m+1),z=t*t;
    static constexpr double coefficients[]={1.0/13,1.0/11,1.0/9,1.0/7,1.0/5,1.0/3,1.0};
    const double y=2*t*horner(z,1.0/15+z/17,coefficients,sizeof coefficients/sizeof *coefficients);
    return (e*0.69314718036912381649+y)+e*1.90821492927058770002e-10;
}
NEPTUN_MATH_SHARED inline double log10(double x){return compact_math::log(x)*0.43429448190325182765;}
// Identical release law for observation peak and wall-clock pulse peak.
// Keep multiplication and subtraction order; do not change to an FMA.
NEPTUN_MATH_SHARED inline double decay_toward(double target,double held,double elapsed,double release){
    return target+(held-target)*compact_math::exp(-elapsed/release);
}
#undef NEPTUN_MATH_SHARED
inline Level dbfs(double p){
    if(!std::isfinite(p)||p<0)return {};
    return {true,p==0?-std::numeric_limits<double>::infinity():10*compact_math::log10(p/full_scale_power)};
}
inline double follow(double previous,double value,double dt,Response r){
    const double tau=value>previous?r.attack:r.release;
    return previous+(value-previous)*(-compact_math::expm1(-dt/tau));
}
inline Tone tone(Level l,ToneConfig c) {
    if (!l.valid||!std::isfinite(l.db)||!std::isfinite(c.low)||!std::isfinite(c.high)||
        c.high<=c.low||!std::isfinite(c.high-c.low)||!std::isfinite(c.min_hz)||
        !std::isfinite(c.max_hz)||c.min_hz<=0||c.max_hz<c.min_hz||
        !std::isfinite(c.squelch)||l.db<c.squelch) return {};
    const double x=std::clamp<double>((l.db-c.low)/(c.high-c.low),0.0,1.0);
    return {true,compact_math::exp((1-x)*compact_math::log(c.min_hz)+x*compact_math::log(c.max_hz))};
}

}
