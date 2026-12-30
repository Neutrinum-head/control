// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "scale_calibration.hpp"
namespace neptun_indicator::relative_zero {
namespace pv=presentation;
namespace cal=scale_calibration;
// Temporary display projection only; never published to setup, SD or DSP.
// Use the displayed HI directly. Temporary R does not need the two
// reserve cells or the saved LO constraints of terminated calibration.
struct Projection {
    int16_t floor{};
    uint16_t span{};
    uint32_t gain{};
    bool prepare(const Scale& original,int16_t level){
        int16_t hi;
        if(level<-1200||!cal::display_db10(cal::high(original),true,hi)||hi>300||hi<=level)return false;
        floor=level;span=uint16_t(hi-level);
        gain=((60u<<23)+span-1u)/span;
        return true;
    }
#if defined(__ARM_ARCH_6M__)
    __attribute__((noipa))
#endif
    uint8_t count(int16_t level)const{
        if(level<=floor)return 0;
        const unsigned delta=unsigned(level-floor);
        if(delta>=span)return 60;
        // Round half up exactly. Below a half-step the nearest rational
        // is >=1/(2*span) away. Reciprocal error is <delta/2^23,
        // with 2*delta*span <= 2*1499*1500 < 2^23. Ties round up.
        return uint8_t((delta*gain+(1u<<22))>>23);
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
        // prepare() admits only finite in-range references below HI.
        // A failed preparation does not arm the display or alter row.
        if((row.flags&7)!=7||row.primary_count>60||row.secondary_count>60||!scale[0].prepare(s.avg_scale,row.primary)||!scale[1].prepare(s.act_scale,row.secondary))return false;
        remember(row);row.primary_count=row.secondary_count=0;return true;
    }
#if defined(__ARM_ARCH_6M__)
    __attribute__((noipa))
#endif
    bool update(pv::Row& row){
        if(!valid(row))return false;
        remember(row);row.primary_count=scale[0].count(row.primary);row.secondary_count=scale[1].count(row.secondary);return true;
    }
};
static_assert(sizeof(State)==20,"two bounded integer projections");
}
