// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../indicator_math.hpp"
// 31-tap symmetric half-band for bounded narrow centered RX measurements,
// Hamming window, Q15 coefficients with exact unity DC gain.
// Caller provides a complete contiguous history; no invented gap samples.
namespace neptun_indicator::fir_decimate2 {
constexpr unsigned taps=31,delay=15,factor=2;
inline constexpr int16_t side[8]={10352,-3171,1606,-876,461,-220,96,-56};
struct IQ {float i,q;};
template<class Reader>
#if (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_FIR_HOST)) && !defined(NEPTUN_RF_CAL_ROLE)
// Keep the two Q15 accumulators out of the register-heavy IIR/mixer loop.
// The retained output still uses the same eight symmetric pairs in order.
#if defined(__ARM_ARCH_7EM__)
// Keep the FIR separate but let the compiler see its register usage.
__attribute__((noinline,noclone,optimize("Os")))
#else
__attribute__((noipa))
#endif
#endif
inline IQ output_scalar(Reader read,unsigned last){
    // last >= taps-1; center is last-delay. Evaluate only retained output.
    const unsigned center=last-delay;
    const auto x=read(center);
    int32_t i=16384*int32_t(x.i),q=16384*int32_t(x.q);
#if (defined(__ARM_ARCH_7EM__) || defined(NEPTUN_G11_FIR_HOST)) && !defined(NEPTUN_RF_CAL_ROLE)
    // Accumulate both symmetric pairs in their original Q15 order.
#if defined(__ARM_ARCH_7EM__)
#pragma GCC unroll 1
#endif
    for(unsigned k=0;k<8;k+=2){
        const unsigned offset=2*k+1;
        const auto a=read(center-offset),b=read(center+offset);
        i+=side[k]*(int32_t(a.i)+b.i);
        q+=side[k]*(int32_t(a.q)+b.q);
        const auto c=read(center-offset-2),d=read(center+offset+2);
        i+=side[k+1]*(int32_t(c.i)+d.i);
        q+=side[k+1]*(int32_t(c.q)+d.q);
    }
#else
    for(unsigned k=0;k<8;++k){
        const unsigned offset=2*k+1;
        const auto a=read(center-offset),b=read(center+offset);
        i+=side[k]*(int32_t(a.i)+b.i);
        q+=side[k]*(int32_t(a.q)+b.q);
    }
#endif
    // Worst absolute accumulator < 128*(16384+2*16838) < INT32_MAX.
    return {float(i)*(1.0f/32768),float(q)*(1.0f/32768)};
}
// Signed ADC pair sums fit int16_t; Q15 coefficients and full FIR
// accumulation are bounded by 128*(16384+2*16838) < INT32_MAX.
inline int32_t mac_pair(int32_t acc,int32_t a,int32_t b,int16_t x,int16_t y){
#if defined(__ARM_ARCH_7EM__) && defined(__ARM_FEATURE_DSP)
    const uint32_t ab=uint32_t(uint16_t(a))|(uint32_t(uint16_t(b))<<16);
    const uint32_t xy=uint32_t(uint16_t(x))|(uint32_t(uint16_t(y))<<16);
    int32_t out;
    asm("smlad %0, %1, %2, %3" : "=r"(out) : "r"(ab),"r"(xy),"r"(acc));
    return out;
#else
    return acc+a*int32_t(x)+b*int32_t(y);
#endif
}
template<class Reader>
inline IQ output_paired(Reader read,unsigned last){
    const unsigned center=last-delay;
    const auto x=read(center);
    int32_t i=16384*int32_t(x.i),q=16384*int32_t(x.q);
    for(unsigned k=0;k<8;k+=2){
        const unsigned offset=2*k+1;
        const auto a=read(center-offset),b=read(center+offset);
        const auto c=read(center-offset-2),d=read(center+offset+2);
        i=mac_pair(i,int32_t(a.i)+b.i,int32_t(c.i)+d.i,side[k],side[k+1]);
        q=mac_pair(q,int32_t(a.q)+b.q,int32_t(c.q)+d.q,side[k],side[k+1]);
    }
    return {float(i)*(1.0f/32768),float(q)*(1.0f/32768)};
}
template<class Reader>
inline IQ output(Reader read,unsigned last){
#if defined(NEPTUN_A09_SIMD)
    return output_paired(read,last);
#else
    return output_scalar(read,last);
#endif
}
}
