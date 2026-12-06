// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
namespace neptun_indicator::visual_peak {
// Visual history only. Independent of M4 amplitude/ACT filtering.
// Millisecond ticks, elapsed modulo 2^32. Session resets clear history.
struct Peak {
    uint32_t at{};
    uint8_t level{};
    void reset(){level=0;}
    unsigned value(uint32_t now)const{
        if(!level)return 0;
        const uint32_t age=now-at;
        const uint32_t decay=age>500?(age-500)/50:0;
        return decay>=level?0:level-decay;
    }
    void observe(unsigned n,uint32_t now){
        if(n&&n<=60&&n>=value(now)){level=uint8_t(n);at=now;}
    }
};
struct Pair {
    Peak avg,act;
    void reset(){avg.reset();act.reset();}
    uint16_t packed(uint32_t now)const{
        return uint16_t(avg.value(now)|(act.value(now)<<8));
    }
};
}
