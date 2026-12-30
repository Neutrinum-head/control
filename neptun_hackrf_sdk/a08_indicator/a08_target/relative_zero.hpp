// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "scale_calibration.hpp"
namespace neptun_indicator::relative_zero {
namespace pv=presentation;
namespace cal=scale_calibration;
// Temporary display projection only; never published to setup, SD or DSP.
// Use the calibrated ZERO span to keep HI fixed, but the selected reference is zero.
struct Projection {
    int16_t floor{};
    uint16_t gain{}; // Q12 LED / dB10, rounded once on explicit reference.
    bool prepare(const Scale& original,int16_t level){
        Scale tmp=original;
        if(!cal::zero_two(tmp,level))return false;
        int q;
        if(!cal::checked_trunc(423.7241379310345/tmp.step+0.5,q)||q<=0||q>25425)return false;
        floor=level;gain=uint16_t(q);return true;
    }
#if defined(__ARM_ARCH_6M__)
    __attribute__((noipa))
#endif
    uint8_t count(int16_t level)const{
        // |level-floor| <= 65533; gain<=25425. All intermediates fit int32.
        const int32_t x=2048+(int32_t(level)-floor)*gain;
        if(x<=0)return 0;
        const unsigned n=unsigned(x)>>12;
        return uint8_t(n>60?60:n);
    }
};
struct State {
    Projection scale[2]{};
    // Save original quantized UI counts only; raw dB is never altered.
    uint16_t absolute=65;
    bool active()const{return absolute!=65;}
    bool available()const{return uint8_t(absolute)<64;}
    bool suspended()const{return absolute==64;}
    // Called only for an active toggle. The reference is retained.
    void suspend(){absolute=64;}
    void reset(){absolute=65;}
    void remember(pv::Row& row){absolute=uint16_t(row.primary_count|(row.secondary_count<<8));}
    void restore(pv::Row& row){
        if(available()){row.primary_count=uint8_t(absolute);row.secondary_count=uint8_t(absolute>>8);}reset();
    }
    static bool valid(const pv::Row& row){
        return (row.flags&7)==7&&pv::finite(row.primary)&&pv::finite(row.secondary)&&
            row.primary_count<=60&&row.secondary_count<=60;
    }
#if defined(__ARM_ARCH_6M__)
    __attribute__((noipa))
#endif
    bool start(const channel::Settings& s,pv::Row& row){
        // prepare() calls the original zero_two() which independently
        // rejects each non-finite code. Do not repeat those two tests.
        // A failed preparation does not arm the display or alter row.
        if((row.flags&7)!=7||row.primary_count>60||row.secondary_count>60||!scale[0].prepare(s.avg_scale,row.primary)||!scale[1].prepare(s.act_scale,row.secondary))return false;
        remember(row);row.primary_count=row.secondary_count=0;return true;
    }
#if defined(__ARM_ARCH_6M__)
    __attribute__((noipa))
#endif
    bool update(pv::Row& row){
        if(!valid(row)||!scale[0].gain)return false;
        remember(row);row.primary_count=scale[0].count(row.primary);row.secondary_count=scale[1].count(row.secondary);return true;
    }
};
static_assert(sizeof(State)==10,"separate compact UI projection");
}
