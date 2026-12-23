// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include "../indicator_math.hpp"
#include "settings_validation.hpp"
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
#if defined(NEPTUN_A09_EXPONENT_BITS) || defined(NEPTUN_A09_UNIFIED_BITS)
// Exactly scale a normal binary64 value by a power of two when the
// result remains normal. Keep original rounding path for subnormal,
// overflow and special values; k belongs to the normal pow2 domain.
inline double scale_normal(double y,int k){
    const uint64_t u=bits(y);
    const int e=int((u>>52)&2047);
    const int target=e+k;
    if(e>0&&e<2047&&target>0&&target<2047)
        return number((u&0x800fffffffffffffULL)|(uint64_t(target)<<52));
    return y*pow2(k);
}
// The input mantissa is first made positive and normal in [1,2).
// 0x3ff6a09e667f3bcd is the original binary64 sqrt(2) threshold.
// Halving a normal [1,2) mantissa changes only its exponent.
inline double normalized_mantissa(uint64_t u,int& e){
    uint64_t m=(u&0x000fffffffffffffULL)|0x3ff0000000000000ULL;
    if(m>0x3ff6a09e667f3bcdULL){m-=uint64_t(1)<<52;++e;}
    return number(m);
}
#endif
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
    // Both signed zeros previously reduce to exactly 1. Avoid Horner,
    // range reduction and software FP64 operations during peak hold.
#if defined(NEPTUN_A09_UNIFIED_BITS)
    const uint64_t u=bits(x),m=u&0x7fffffffffffffffULL;
    if(!m)return 1;
    if(m>0x7ff0000000000000ULL)return x;
    const bool negative=(u>>63)!=0;
    if(negative){if(m>bits(745.1332191019411))return 0;}
    else if(m>bits(709.782712893384))return std::numeric_limits<double>::infinity();
    const int k=int(x*1.4426950408889634074+(negative?-0.5:0.5));
#else
    if((bits(x)<<1)==0)return 1;
    if(std::isnan(x))return x;
    if(x>709.782712893384)return std::numeric_limits<double>::infinity();
    if(x< -745.1332191019411)return 0;
    const int k=int(x*1.4426950408889634074+(x>=0?0.5:-0.5));
#endif
    const double r=(x-k*0.69314718036912381649)-k*1.90821492927058770002e-10;
    const double y=1+exp_tail(r);
    if(k>1023)return (y*2)*pow2(1023);
    if(k< -1022)return (y*pow2(k+54))*0x1p-54;
#if defined(NEPTUN_A09_EXPONENT_BITS)
    return scale_normal(y,k);
#else
    return y*pow2(k);
#endif
}
NEPTUN_MATH_SHARED inline double expm1(double x){
#if defined(NEPTUN_A09_UNIFIED_BITS)
    if((bits(x)&0x7fffffffffffffffULL)<=bits(0.34657359027997265))return exp_tail(x);
#else
    if(x>=-0.34657359027997265&&x<=0.34657359027997265)return exp_tail(x);
#endif
    return compact_math::exp(x)-1;
}
#if defined(NEPTUN_A09_LOG_PAIR)
// One normalized mantissa polynomial for both absolute and relative levels.
// Retain the original binary64 order and separate exponent finishing.
// This is exact reuse, not a change to the precision of protective decisions.
struct LogParts {int exponent;double mantissa_log;};
NEPTUN_MATH_SHARED inline LogParts log_parts(double m,int e){
    const double t=(m-1)/(m+1),z=t*t;
    static constexpr double coefficients[]={1.0/13,1.0/11,1.0/9,1.0/7,1.0/5,1.0/3,1.0};
    return {e,2*t*horner(z,1.0/15+z/17,coefficients,sizeof coefficients/sizeof *coefficients)};
}
inline double log_finish(LogParts p,int offset=0){
    const int e=p.exponent+offset;
    return (e*0.69314718036912381649+p.mantissa_log)+e*1.90821492927058770002e-10;
}
#endif
NEPTUN_MATH_SHARED inline double log(double x){
#if defined(NEPTUN_A09_UNIFIED_BITS)
    uint64_t u=bits(x);
    const uint64_t magnitude=u&0x7fffffffffffffffULL;
    if(!magnitude)return -std::numeric_limits<double>::infinity();
    if(magnitude>0x7ff0000000000000ULL)return x;
    if(u>>63)return std::numeric_limits<double>::quiet_NaN();
    if(magnitude==0x7ff0000000000000ULL)return x;
    int e=int((u>>52)&2047)-1023;
#else
    if(x==0)return -std::numeric_limits<double>::infinity();
    if(x<0)return std::numeric_limits<double>::quiet_NaN();
    if(!std::isfinite(x))return x;
    uint64_t u=bits(x);int e=int((u>>52)&2047)-1023;
#endif
    if(e==-1023){u=bits(x*0x1p54);e=int((u>>52)&2047)-1023-54;}
#if defined(NEPTUN_A09_EXPONENT_BITS) || defined(NEPTUN_A09_UNIFIED_BITS)
    const double m=normalized_mantissa(u,e);
#else
    double m=number((u&0x000fffffffffffffULL)|0x3ff0000000000000ULL);
    if(m>1.4142135623730950488){m*=0.5;++e;}
#endif
#if defined(NEPTUN_A09_LOG_PAIR)
    return log_finish(log_parts(m,e));
#else
    const double t=(m-1)/(m+1),z=t*t;
    static constexpr double coefficients[]={1.0/13,1.0/11,1.0/9,1.0/7,1.0/5,1.0/3,1.0};
    const double y=2*t*horner(z,1.0/15+z/17,coefficients,sizeof coefficients/sizeof *coefficients);
    return (e*0.69314718036912381649+y)+e*1.90821492927058770002e-10;
#endif
}
NEPTUN_MATH_SHARED inline double log10(double x){return compact_math::log(x)*0.43429448190325182765;}
// Identical release law for observation peak and wall-clock pulse peak.
// Keep multiplication and subtraction order; do not change to an FMA.
NEPTUN_MATH_SHARED inline double decay_toward(double target,double held,double elapsed,double release){
#if defined(NEPTUN_A09_HOLD_COMPACT)
    // Valid positive finite release, signed zero elapsed: factor is 1.
    // Reuse the existing classifier and one final rounded addition.
    // Invalid release and nonzero elapsed retain the original arithmetic.
    double delta=held-target;
    if((bits(elapsed)<<1)!=0||!settings_validation::positive(release))
        delta*=compact_math::exp(-elapsed/release);
    return target+delta;
#elif defined(NEPTUN_A09_HOLD_RATIO)
    // Smaller candidate: skip the division, retain shared exp zero
    // fast path and original multiply/add. No new persistent state.
    const double x=(bits(elapsed)<<1)==0&&settings_validation::positive(release)?
        0.0:-elapsed/release;
    return target+(held-target)*compact_math::exp(x);
#elif defined(NEPTUN_A09_HOLD_EXACT)
    // Historical #677 trial: exact, but +72 B linked M4.
    const double delta=held-target;
    if((bits(elapsed)<<1)==0){
        const uint64_t u=bits(release);
        if(u&&u<0x7ff0000000000000ULL)return target+delta;
    }
    return target+delta*compact_math::exp(-elapsed/release);
#else
    // #671 reference. Keep available for resource and rollback admission.
    return target+(held-target)*compact_math::exp(-elapsed/release);
#endif
}
#if defined(NEPTUN_A09_NATIVE_ENV_SQRT)
// Validated nonnegative finite binary32 only. Same instruction already used
// by the integer square-root seed and indicator_root. No FPSCR changes.
__attribute__((always_inline)) inline float native_root_nonnegative(float x){
#if defined(__ARM_ARCH_7EM__) && defined(__ARM_FP) && (__ARM_FP & 4)
    float y;asm("vsqrt.f32 %0, %1" : "=t"(y) : "t"(x));return y;
#else
    return std::sqrt(x);
#endif
}
#endif
// Correctly rounded sqrt of the SAME binary64 conversion of a nonnegative
// integer as sqrt(double(n)). This domain has no NaNs, infinities or subnormals.
// With even exponent e, sqrt significand = sqrt(M * 2^52).
// Seed its first 24 bits using binary32 sqrt, then restore exact remainder
// for the remaining 29 bit pairs. Integer radicand never needs 106-bit storage.
NEPTUN_MATH_SHARED inline double sqrt_uint(uint64_t n){
    if(!n)return 0;
    const uint64_t u=bits(double(n));
    unsigned e=unsigned((u>>52)&2047u)-1023u;
    uint64_t m=(u&0x000fffffffffffffULL)|0x0010000000000000ULL;
    if(e&1u){m<<=1;--e;}
    const uint64_t prefix=m>>6;
    // prefix is in [2^46,2^48). Construct a truncated binary32
    // approximation from its leading 24 bits. This avoids the software
    // uint64-to-float conversion; the exact integer correction below
    // removes the truncation and sqrt rounding errors.
    static_assert(sizeof(float)==4&&std::numeric_limits<float>::is_iec559,"binary32 required");
    const bool upper=prefix>=(uint64_t(1)<<47);
#if defined(NEPTUN_A09_COMPACT_SQRT)
    // Two constant shifts avoid general 64-bit variable-shift lowering.
    const uint32_t significand=upper?uint32_t(prefix>>24):uint32_t(prefix>>23);
#else
    const uint32_t significand=uint32_t(prefix>>(upper?24:23));
#endif
    const uint32_t f_bits=(uint32_t(127+46+unsigned(upper))<<23)|(significand&0x7fffffu);
    float f;
    std::memcpy(&f,&f_bits,sizeof f);
    float seed;
#if defined(NEPTUN_A09_NATIVE_ENV_SQRT)
    seed=native_root_nonnegative(f);
#elif defined(__ARM_ARCH_7EM__) && defined(__ARM_FP) && (__ARM_FP & 4)
    // Scalar VFP instruction, same binary32 operation as the host seed.
    asm("vsqrt.f32 %0, %1" : "=t"(seed) : "t"(f));
#else
    seed=std::sqrt(f);
#endif
    // The seed and its correction stay <= 2^24, so the square's
    // first differences fit uint32_t. Widen only for the square itself
    // and the final exact 53-bit significand recurrence.
    uint32_t initial=uint32_t(seed);
#if defined(NEPTUN_A09_COMPACT_SQRT)
    // prefix is in [2^46,2^48), truncated FP32 error < 2^24.
    // sqrt changes by <1, FP32 rounding contributes <=1, and the
    // integer seed is within 3 of the exact real root. Hence the
    // signed difference prefix-seed^2 is strictly within +/-2^27.
    // Compute the exact difference before narrowing; its bound also
    // covers the monotonic corrections until floor(sqrt(prefix)).
    const int64_t delta=int64_t(prefix)-int64_t(uint64_t(initial)*initial);
    int32_t residual=int32_t(delta);
    while(residual<0){residual+=int32_t(2u*initial-1);--initial;}
    while(uint32_t(residual)>2u*initial){residual-=int32_t(2u*initial+1);++initial;}
    uint64_t root=initial,rem=uint32_t(residual);
#else
    uint64_t square=uint64_t(initial)*initial;
    while(square>prefix){square-=2u*initial-1;--initial;}
    while(prefix-square>2u*initial){square+=2u*initial+1;++initial;}
    uint64_t root=initial,rem=prefix-square;
#endif
    uint32_t tail=uint32_t(m&63u)<<26;
    // Exact square: the remaining radicand pairs are all zero.
    if(!rem&&!tail)root<<=29;
    else for(unsigned i=0;i<29;++i){
        rem=(rem<<2)|(tail>>30);tail<<=2;
        const uint64_t trial=(root<<2)|1u;
        root<<=1;
        if(rem>=trial){rem-=trial;++root;}
    }
    // N is integer: midpoint (root+1/2)^2 is never integral.
    // Round to nearest exactly, including carry into exponent.
    if(rem>root)++root;
    return number((uint64_t(e/2+1023u)<<52)+(root-0x0010000000000000ULL));
}
// Exact restoring integer square root of the rounded binary64 input.
// Consume the 106-bit normalized radicand as 53 pairs: 54 mantissa
// bits (including leading zero if needed), then 52 zero bits.
// root and remainder fit in uint64_t throughout. No binary32 conversion.
NEPTUN_MATH_SHARED inline double sqrt_uint_restoring(uint64_t n){
    if(!n)return 0;
    const uint64_t u=bits(double(n));
    unsigned e=unsigned((u>>52)&2047u)-1023u;
    uint64_t m=(u&0x000fffffffffffffULL)|0x0010000000000000ULL;
    if(e&1u){m<<=1;--e;}
    uint64_t stream=m<<10,root=0,rem=0;
    for(unsigned i=0;i<53;++i){
        rem=(rem<<2)|(stream>>62);
        stream<<=2;
        const uint64_t trial=(root<<2)|1u;
        root<<=1;
        if(rem>=trial){rem-=trial;++root;}
    }
    if(rem>root)++root;
    return number((uint64_t(e/2+1023u)<<52)+(root-0x0010000000000000ULL));
}
#if defined(NEPTUN_A09_LOG_PAIR)
// Only positive normal power with normal p/16384: the mantissa is identical.
// Do not change order to log(p)-14*ln(2), which can change exact decisions.
NEPTUN_MATH_SHARED inline bool paired_dbfs(double p,Level& absolute,double& raw_log10){
    static_assert(full_scale_power==16384.0,"power-of-two normalization");
    const uint64_t u=bits(p);
    const unsigned e0=unsigned(u>>52);
    if(e0<=14||e0>=2047)return false;
    int e=int(e0)-1023;
    const double m=normalized_mantissa(u,e);
    const auto parts=log_parts(m,e);
    raw_log10=log_finish(parts)*0.43429448190325182765;
    absolute={true,10*(log_finish(parts,-14)*0.43429448190325182765)};
    return true;
}
#endif
#undef NEPTUN_MATH_SHARED
// Candidate FP32 kernels for bounded DSP domains. Neither replaces the
// existing binary64 state math. M4 FPU executes ordinary float operations;
// there is no native LOG/EXP instruction. Keep explicit domain checks.
namespace fp32 {
static_assert(sizeof(float)==4&&std::numeric_limits<float>::is_iec559,"binary32 required");
inline uint32_t bits(float x){uint32_t u;std::memcpy(&u,&x,4);return u;}
inline float number(uint32_t u){float x;std::memcpy(&x,&u,4);return x;}
inline bool power_db10(float p,float& out){
    const uint32_t u=bits(p);
    const unsigned exponent=(u>>23)&255u;
    if(u>>31||!exponent||exponent==255)return false;
    int e=int(exponent)-127;
    float m=number((u&0x7fffffu)|0x3f800000u);
    if(m>1.41421356237f){m*=0.5f;++e;}
    const float t=(m-1.0f)/(m+1.0f),z=t*t;
    const float ln=2.0f*t*(1.0f+z*(1.0f/3.0f+z*(1.0f/5.0f+z*(1.0f/7.0f+z/9.0f))));
    out=float(e)*30.1029995664f+ln*43.4294481903f;
    return true;
}
// Bounded negative exponential used by future release/smoothing kernels.
// Outside [-16,0] the caller must retain the general binary64 path.
inline bool release_exp(float x,float& out){
    if(!(x>=-16.0f&&x<=0.0f))return false;
    const int k=int(x*1.44269504089f-0.5f);
    // Split ln(2) to reduce cancellation in range reduction.
    const float r=(x-float(k)*0.693145751953125f)-float(k)*1.42860676533e-6f;
    const float p=1.0f+r*(1.0f+r*(0.5f+r*(1.0f/6.0f+r*(1.0f/24.0f+r*(1.0f/120.0f+r/720.0f)))));
    out=p*number(uint32_t(k+127)<<23);
    return true;
}
}
#if defined(NEPTUN_A09_LINEAR_ACT)
#if defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline int32_t round_small(double x){
    const uint32_t high=uint32_t(bits(x)>>32);
    const int e=int((high>>20)&0x7ffu)-1023;
    if(e< -1||e>16)return 0;
    const uint32_t m=e==-1?1u:((0x100000u|(high&0xfffffu))+(1u<<(19-e)))>>(20-e);
    return high&0x80000000u?-int32_t(m):int32_t(m);
}
#endif
inline Level dbfs(double p){
#if defined(NEPTUN_A09_UNIFIED_BITS)
    static_assert(full_scale_power==16384.0,"exact power-of-two normalization");
    const uint64_t u=bits(p),m=u&0x7fffffffffffffffULL;
    if(!m)return {true,-std::numeric_limits<double>::infinity()};
    if(u>=0x7ff0000000000000ULL)return {};
    // For a normal result this is exact division by 2^14. Subnormal
    // or underflow results retain original IEEE rounding by division.
    const double scaled=(u>>52)>14?number(u-(uint64_t(14)<<52)):p/full_scale_power;
    return {true,10*compact_math::log10(scaled)};
#else
    if(!settings_validation::nonnegative(p))return {};
    return {true,(bits(p)&0x7fffffffffffffffULL)==0?-std::numeric_limits<double>::infinity():10*compact_math::log10(p/full_scale_power)};
#endif
}
// Indicator-only scalar candidates. Exact validation and the original
// binary64 oracle stay independent. These kernels never read RF or IPC.
inline float indicator_root(uint64_t n){
#if defined(NEPTUN_A09_LINEAR_ACT_FP32)
    // Two native unsigned word conversions, not a software uint64->float.
    const float x=float(uint32_t(n>>32))*0x1p32f+float(uint32_t(n));
#else
    const float x=float(n);
#endif
#if defined(NEPTUN_A09_NATIVE_ENV_SQRT)
    return native_root_nonnegative(x);
#elif defined(__ARM_ARCH_7EM__) && defined(__ARM_FP) && (__ARM_FP & 4)
    float y;asm("vsqrt.f32 %0, %1" : "=t"(y) : "t"(x));return y;
#else
    return std::sqrt(x);
#endif
}
inline float indicator_dbfs_normal(uint64_t u){
    const int e=int((u>>52)&2047u)-1023-14;
    const float m=float(uint32_t(u>>29)&0x7fffffu)*0x1p-23f;
    return 3.01029995664f*(float(e)+m+m*(1.0f-m)*(0.42f-0.14f*m));
}
#if defined(NEPTUN_A09_COMMON_ENERGY)
// Validated finite fractional variance; independent Q16/Q8 moments stay exact.
// Split uint64 conversion avoids a software uint64->float helper.
// The production visual ACT path works directly on binary32 power.
// Same polynomial as indicator_dbfs_normal, but no binary64 square,
// comparison, conversion to double power or mantissa extraction.
inline float visual_dbfs(float power){
    const uint32_t u=fp32::bits(power);
    const int e=int((u>>23)&255u)-127-14;
    const float m=float(u&0x7fffffu)*0x1p-23f;
    return 3.01029995664f*(float(e)+m+m*(1.0f-m)*(0.42f-0.14f*m));
}
inline float activity_power(uint64_t variance,uint32_t count){
    const float v=float(uint32_t(variance>>32))*0x1p32f+float(uint32_t(variance));
    const float n=float(count)*256.0f;
    return v/(n*n);
}
#endif
inline double indicator_pulse_excess(uint32_t peak,uint32_t count,uint32_t sum){
    // Caller supplies validated fractional moments. Bounds keep both
    // exact squares below 2^64. Difference of squares avoids cancellation.
    const uint64_t p=uint64_t(peak)*count*count,s=uint64_t(sum)*sum;
    if(p<=s)return 0;
    const float n=float(count);
    return double(float(p-s)/(256.0f*n*(indicator_root(peak)*n+float(sum))));
}
#if defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline Level indicator_dbfs(double p,double step){
    const uint64_t u=bits(p);
    // Keep all exceptional and high-resolution custom scale semantics.
    if(step<0.1||u<bits(0x1p-100)||u>bits(32768.0))return dbfs(p);
    return {true,double(indicator_dbfs_normal(u))};
}
inline double indicator_decay(double target,double held,double elapsed,double release){
    if(!elapsed)return held;
    const float r=float(release),dt=float(elapsed);
    float factor;
    if(!(r>0&&std::isfinite(r)&&std::isfinite(dt))||
       !fp32::release_exp(-dt/r,factor))
        return decay_toward(target,held,elapsed,release);
    const double value=double(float(target)+(float(held)-float(target))*factor);
    // Do not shift the original zero-tail cutoff by rounding.
    if(target==0&&value>0x1.f8p-23&&value<0x1.04p-22)
        return decay_toward(target,held,elapsed,release);
    return value;
}
inline double follow(double previous,double value,double dt,Response r){
    const double tau=value>previous?r.attack:r.release;
    return previous+(value-previous)*(-compact_math::expm1(-dt/tau));
}
// The endpoint logs depend only on validated, immutable configuration.
// Store their original binary64 values; keep the interpolation order.
struct ToneEndpoints {
    double low_log{},high_log{};
#if defined(NEPTUN_A09_PREPARED) || defined(NEPTUN_A09_HARMONY_FULL)
    double span{};
#endif
};
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((noipa))
#endif
inline ToneEndpoints tone_endpoints(const ToneConfig& c){
    return {compact_math::log(c.min_hz),compact_math::log(c.max_hz)
#if defined(NEPTUN_A09_PREPARED) || defined(NEPTUN_A09_HARMONY_FULL)
        ,c.high-c.low
#endif
    };
}
// Single numeric body for both checked and configured paths. Avoid
// caller-specific constant propagation in bit-exact differential tests.
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((noipa))
#endif
inline Tone tone_configured(Level l,const ToneConfig& c,const ToneEndpoints& endpoints) {
    if(!l.valid||!settings_validation::finite(l.db)||l.db<c.squelch)return {};
#if defined(NEPTUN_A09_PREPARED) || defined(NEPTUN_A09_HARMONY_FULL)
    // Same rounded binary64 span, once per validated channel configuration.
    const double x=std::clamp<double>((l.db-c.low)/endpoints.span,0.0,1.0);
#else
    const double x=std::clamp<double>((l.db-c.low)/(c.high-c.low),0.0,1.0);
#endif
    return {true,compact_math::exp((1-x)*endpoints.low_log+x*endpoints.high_log)};
}
inline Tone tone(Level l,ToneConfig c) {
    if(!settings_validation::finite(c.low)||!settings_validation::finite(c.high)||
       c.high<=c.low||!settings_validation::finite(c.high-c.low)||
       !settings_validation::positive(c.min_hz)||!settings_validation::finite(c.max_hz)||
       c.max_hz<c.min_hz||!settings_validation::finite(c.squelch))return {};
    if(!l.valid||!settings_validation::finite(l.db)||l.db<c.squelch)return {};
    return tone_configured(l,c,tone_endpoints(c));
}

}
