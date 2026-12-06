// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
namespace neptun_indicator::visual_peak {
// Visual history only. Independent of M4 amplitude/ACT filtering.
// Millisecond ticks, elapsed modulo 2^32. Session resets clear history.
#if defined(__ARM_ARCH_6M__)
#define NEPTUN_PEAK_SHARED __attribute__((noipa))
#else
#define NEPTUN_PEAK_SHARED
#endif
struct Peak {
    uint32_t at{};
    uint8_t level{};
    void reset(){level=0;}
    NEPTUN_PEAK_SHARED unsigned value(uint32_t now)const{
        if(!level)return 0;
        const uint32_t age=now-at;
        const uint32_t decay=age>500?(age-500)/50:0;
        return decay>=level?0:level-decay;
    }
    NEPTUN_PEAK_SHARED void observe(unsigned n,uint32_t now){
        if(n&&n<=60&&n>=value(now)){level=uint8_t(n);at=now;}
    }
};
struct Pair {
    Peak avg,act;
    void reset(){avg.reset();act.reset();}
    NEPTUN_PEAK_SHARED uint16_t packed(uint32_t now)const{
        return uint16_t(avg.value(now)|(act.value(now)<<8));
    }
};
#undef NEPTUN_PEAK_SHARED
}
