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
inline IQ output(Reader read,unsigned last){
    // last >= taps-1; center is last-delay. Evaluate only retained output.
    const unsigned center=last-delay;
    const auto x=read(center);
    int32_t i=16384*int32_t(x.i),q=16384*int32_t(x.q);
    for(unsigned k=0;k<8;++k){
        const unsigned offset=2*k+1;
        const auto a=read(center-offset),b=read(center+offset);
        i+=side[k]*(int32_t(a.i)+b.i);
        q+=side[k]*(int32_t(a.q)+b.q);
    }
    // Worst absolute accumulator < 128*(16384+2*16838) < INT32_MAX.
    return {float(i)*(1.0f/32768),float(q)*(1.0f/32768)};
}
}
