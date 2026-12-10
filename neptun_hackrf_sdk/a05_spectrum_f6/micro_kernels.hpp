// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
#ifndef F10E_MATH_ATTR

#if defined(NEPTUN_F10E_IPA_MATH)
#define F10E_MATH_ATTR __attribute__((noinline,noclone))
#else
#define F10E_MATH_ATTR __attribute__((noipa))
#endif
#endif
namespace neptun_mk {
// Valid hybrid FFT: abs(d)<=N/2, N=256..2048, s=1..9,
// q=320000000/(2^(fft_shift+s)). If q is divisible by 16,
// abs(d)*(q/16)<=1,280,000,000. Otherwise q<=625000,
// abs(d)*q<=640,000,000, including the rounding offset.
// Same signed nearest rounding as the previous int64 expression.
F10E_MATH_ATTR inline int32_t hybrid_offset32(int32_t d,uint32_t q){
    if(!(q&15u))return d*int32_t(q>>4);
    const int32_t v=d*int32_t(q);
    return v<0?-((-v+8)>>4):(v+8)>>4;
}
// Exact kHz conversion: 125*k fits uint32 up to 34,359,738 kHz.
// Retain the generic result for every uint32 argument, not just RF inputs.
F10E_MATH_ATTR inline int64_t khz_hz(uint32_t k){
    if(k<=34359738u)return int64_t(uint64_t(k*125u)<<3u);
    return int64_t(k)*1000;
}

// Exact decimal keypad conversion over existing 0..9999 input domain.
F10E_MATH_ATTR inline bool exact_million(int64_t n,unsigned& out){
    if(n<0||n>9999000000LL)return false;
    unsigned q=0;
    while(n>=4000000000LL){n-=4000000000LL;q+=4000u;}
    const uint32_t v=uint32_t(n),part=v/1000000u;
    if(v-part*1000000u)return false;
    out=q+part;return true;
}
// Fixed-width least-significant decimal digits; caller owns extent.
F10E_MATH_ATTR inline void fixed_decimal(char* out,unsigned count,uint32_t n){
    while(count){const uint32_t q=n/10u;out[--count]=char('0'+n-q*10u);n=q;}
}
// PRALINE rates integer kHz, FFT256..2048: exact ceil(rate_kHz*205/N).
F10E_MATH_ATTR inline bool dense_span(uint32_t span_khz,uint32_t rate,unsigned fft_shift){
    const unsigned shift=8u+fft_shift;
    return span_khz>=((rate/1000u*205u+((1u<<shift)-1u))>>shift);
}
}
