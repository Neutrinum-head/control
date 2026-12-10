// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
namespace neptun_mk {
// Exact kHz conversion: 125*k fits uint32 up to 34,359,738 kHz.
// Retain the generic result for every uint32 argument, not just RF inputs.
__attribute__((noipa)) inline int64_t khz_hz(uint32_t k){
    if(k<=34359738u)return int64_t(uint64_t(k*125u)<<3u);
    return int64_t(k)*1000;
}

// Exact decimal keypad conversion over existing 0..9999 input domain.
__attribute__((noipa)) inline bool exact_million(int64_t n,unsigned& out){
    if(n<0||n>9999000000LL)return false;
    unsigned q=0;
    while(n>=4000000000LL){n-=4000000000LL;q+=4000u;}
    const uint32_t v=uint32_t(n),part=v/1000000u;
    if(v-part*1000000u)return false;
    out=q+part;return true;
}
// Fixed-width least-significant decimal digits; caller owns extent.
__attribute__((noipa)) inline void fixed_decimal(char* out,unsigned count,uint32_t n){
    while(count){const uint32_t q=n/10u;out[--count]=char('0'+n-q*10u);n=q;}
}
// PRALINE rates integer kHz, FFT256..2048: exact ceil(rate_kHz*205/N).
__attribute__((noipa)) inline bool dense_span(uint32_t span_khz,uint32_t rate,unsigned fft_shift){
    const unsigned shift=8u+fft_shift;
    return span_khz>=((rate/1000u*205u+((1u<<shift)-1u))>>shift);
}
}
