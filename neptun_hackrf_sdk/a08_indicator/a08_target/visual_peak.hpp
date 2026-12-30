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
#if !defined(NEPTUN_RF_CAL_ROLE)
// BLE F12 visual flash, specialized for the INDICATOR 60-cell meter.
// Observed values only; this never changes measured dBFS or RF coverage.
struct Flash {
    uint32_t at{};
    uint8_t level{};
    void reset(){level=0;}
    NEPTUN_PEAK_SHARED unsigned value(uint32_t now)const{
        if(!level)return 0;
        const uint32_t age=now-at,decay=age>25?(age-25)/3:0;
        return decay>=level?0:level-decay;
    }
    NEPTUN_PEAK_SHARED void observe(unsigned n,uint32_t now){
        if(n&&n<=60&&n>=value(now)){level=uint8_t(n);at=now;}
    }
};
#endif
struct Pair {
    Peak avg,act;
#if !defined(NEPTUN_RF_CAL_ROLE)
    Flash flash{};
    // A single red edge tick for ADC clipping, never a measured level.
    Peak clip{};
#endif
    void reset(){avg.reset();act.reset();
#if !defined(NEPTUN_RF_CAL_ROLE)
        flash.reset();clip.reset();
#endif
    }
    NEPTUN_PEAK_SHARED uint16_t packed(uint32_t now)const{
        return uint16_t(avg.value(now)|(act.value(now)<<8));
    }
#if !defined(NEPTUN_RF_CAL_ROLE)
    NEPTUN_PEAK_SHARED uint32_t display(uint32_t now)const{
        return uint32_t(packed(now))|(flash.value(now)<<16)|0x01000000u;
    }
#else
    uint16_t display(uint32_t now)const{return packed(now);}
#endif
};
#undef NEPTUN_PEAK_SHARED
}
