// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
namespace neptun_indicator::band_plan {
constexpr uint64_t max_hz=7000000000ULL;
constexpr int32_t offset_bins=256;
// AUTO leaves the pinned PRALINE FPGA DC block/quarter shift intact.
// OFF disables only additional app offset. OFFSET is an explicit test mode.
struct Config {uint8_t rate{},dc{},average{};};
inline bool valid(Config c){return c.rate<=2&&c.dc<=2&&c.average<=3;}
inline uint32_t sample_rate(Config c){return 20000000u>>c.rate;}
inline unsigned blocks(Config c){return 1u<<c.average;}
// A whole MANUAL channel can publish each visit independently. A tiled
// channel or qualified comparison keeps its existing per-tile contract.
inline bool fast_visit(bool manual,uint64_t lo,uint64_t hi,uint64_t start,uint64_t stop){
#if defined(NEPTUN_RF_CAL_ROLE)
    (void)manual;(void)lo;(void)hi;(void)start;(void)stop;return false;
#else
    return manual&&lo<hi&&start==lo&&stop==hi;
#endif
}
inline unsigned visit_blocks(Config c,bool fast){return fast?1u:blocks(c);}
constexpr uint32_t centered_full_rate_width=15000000u;
// Keep the shared width table in one M0 function after dropping the
// duplicate main-screen range-marker query. No change to RF arithmetic.
#if defined(__ARM_ARCH_6M__) && !defined(NEPTUN_RF_CAL_ROLE)
__attribute__((noinline))
#endif
inline uint32_t max_width(Config c){
#if !defined(NEPTUN_RF_CAL_ROLE)
    if(!c.rate&&c.dc!=2)return centered_full_rate_width;
#endif
    return (c.dc==2?4000000u:10000000u)>>c.rate;
}
inline uint32_t min_width(Config c){return (sample_rate(c)+255u)/256u;}
// Configuration is a preferred rate. Narrow measurements use a lower
// supported rate, without rewriting the user profile.
inline Config effective(uint64_t width,Config c){
    while(c.rate<2&&width<min_width(c))++c.rate;
    return c;
}
}
#include "adaptive_rate.hpp"
namespace neptun_indicator::band_plan {
#if !defined(NEPTUN_RF_CAL_ROLE) && !defined(__ARM_ARCH_7EM__)
// UI-only classification for validated preferred RF configurations.
// Once the span fits the preferred rate cap, the width fits uint32.
// The lowest supported rate is 5 MHz; no need to run effective() here.
enum class Fit:uint8_t {Ok,Scan,Minimum,AutoRate};
constexpr uint32_t minimum_supported_width=(5000000u+255u)/256u;
inline Fit fit(uint64_t width,Config c){
    if(width>max_width(c))return Fit::Scan;
    const auto w=uint32_t(width);
    if(w<minimum_supported_width)return Fit::Minimum;
    return w<min_width(c)?Fit::AutoRate:Fit::Ok;
}
// UI classification only. Fit::Ok establishes width >= min_width(c)
// and width <= max_width(c), so the preferred rate changes exactly when
// a whole MANUAL channel fits at the next lower supported rate.
inline bool display_auto_rate(Fit fit,uint64_t width,Config c,bool manual){
    if(fit!=Fit::Ok)return fit==Fit::AutoRate;
    if(!manual||c.rate>=2)return false;
    ++c.rate;
    return uint32_t(width)<=max_width(c);
}
#endif
inline uint32_t filter_width(uint64_t width,Config c){
    return width<min_width(c)?min_width(c):uint32_t(width);
}
struct Slice {uint64_t start,stop;};
#if !defined(__ARM_ARCH_7EM__) && !defined(NEPTUN_RF_CAL_ROLE)
// M0 needs both the end and the width. Narrow only after the 64-bit
// comparison. Twice the largest cap is 30 MHz, including the 15 MHz mode.
inline uint32_t tile_width(uint64_t left,uint32_t cap){
    if(left<=cap)return uint32_t(left);
    return left<2u*cap?(uint32_t(left)+1u)/2u:cap;
}
#endif
// Preconditions: validated logical endpoints and RF configuration.
// The cursor is zero at START/wrap, otherwise the previous slice end.
// Balanced last pair prevents an arbitrarily short remainder.
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline Slice slice(uint64_t lo,uint64_t hi,uint64_t cursor,Config c){
    const uint64_t start=cursor?cursor:lo;
    const uint64_t left=hi-start;
    const uint32_t cap=max_width(c);
#if defined(__ARM_ARCH_7EM__)
    // #609 native M4 expression; #613 common narrowing grew NIN1.
    return {start,left<=cap?hi:start+(left<2u*cap?(left+1u)/2u:cap)};
#elif !defined(NEPTUN_RF_CAL_ROLE)
    return {start,start+tile_width(left,cap)};
#else
    // Narrow only in the bounded branch: left < 2*cap <= 20 MHz.
    return {start,left<=cap?hi:start+(left<2u*cap?(uint32_t(left)+1u)/2u:cap)};
#endif
}
inline uint64_t advance(Slice s,uint64_t hi){return s.stop==hi?0:s.stop;}
inline bool supported(uint64_t width,Config c){
    if(!valid(c))return false;
    return width>=min_width(c)&&width<=max_width(c);
}
#if defined(__ARM_ARCH_7EM__)
// Retain the exact #609 M4 source form. Cortex-M0 keeps its separately
// measured compact arithmetic; both paths have the same integer contract.
inline int32_t shift(uint64_t start,uint64_t stop,Config c={}){
    if(c.dc!=2||start>=stop||stop>max_hz||!valid(c)||stop-start>max_width(c))return 0;
    const uint64_t center=start+(stop-start)/2;
    return center>=sample_rate(c)/8?offset_bins:-offset_bins;
}
inline uint64_t tune(uint64_t start,uint64_t stop,Config c={}){
    const uint64_t center=start+(stop-start)/2;
    const int32_t bins=shift(start,stop,c);
    const auto offset=sample_rate(c)/8;
    return bins>0?center-offset:bins<0?center+offset:center;
}
#else
// Both consumers share the exact original offset admission conditions.
inline bool offset_enabled(uint64_t start,uint64_t stop,uint64_t width,Config c){
    return c.dc==2&&start<stop&&stop<=max_hz&&valid(c)&&width<=max_width(c);
}
inline int32_t shift(uint64_t start,uint64_t stop,Config c={}){
    const uint64_t width=stop-start;
    if(!offset_enabled(start,stop,width,c))return 0;
    const uint64_t center=start+width/2;
    return center>=sample_rate(c)/8?offset_bins:-offset_bins;
}
inline uint64_t tune(uint64_t start,uint64_t stop,Config c={}){
    const uint64_t width=stop-start;
    const uint64_t center=start+width/2;
    if(!offset_enabled(start,stop,width,c))return center;
    const auto offset=sample_rate(c)/8;
    return center>=offset?center-offset:center+offset;
}
#endif
#if !defined(NEPTUN_RF_CAL_ROLE)
// Input is a slice() of a validated channel. A balanced tiled slice is
// at least half the preferred cap, hence never needs minimum-rate repair.
// Only span fits 32 bits. Endpoints and the tuned center remain 64-bit.
struct Visit {
    Config rf;
    uint32_t rate,width;
    uint64_t center;
    int32_t bins;
};
inline Visit plan_visit(Slice s,Config c,bool whole){
    const uint32_t span=uint32_t(s.stop-s.start);
    if(whole){
        // The span already fits the preferred ceiling. Select the slowest
        // fitting rate even for spans that require minimum filter padding.
        const uint32_t cap5=c.dc==2?1000000u:2500000u;
        c.rate=span<=cap5?2:span<=2u*cap5?1:0;
    }
    const auto rate=sample_rate(c);
    const auto minimum=(rate+255u)/256u;
    uint64_t center=s.start+span/2u;
    int32_t bins=0;
    if(c.dc==2){
        const auto delta=rate/8u;
        if(center>=delta){center-=delta;bins=offset_bins;}
        else{center+=delta;bins=-offset_bins;}
    }
    return {c,rate,span<minimum?minimum:span,center,bins};
}
// Resolve one rate for a complete round, including every ZERO sweep.
// Index 0/1/2 means 20/10/5 MS/s. Larger index respects every ceiling.
template<class Entry>
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline uint8_t bank_rate(const Entry* entries,unsigned n,bool all){
    const Entry* solo=nullptr;
    unsigned count=0;
    uint8_t limit=0;
    for(unsigned i=0;i<n;++i){
        const auto& e=entries[i];
        if(!all&&!e.enabled)continue;
        if(e.rf.rate>limit)limit=e.rf.rate;
        solo=&e;++count;
    }
    if(count==1){
        const auto& r=solo->settings.range;
        const uint32_t cap=solo->rf.dc==2?1000000u:2500000u;
        const uint64_t w=r.stop-r.start;
        if(w<=cap)return 2;
        return w<=2*cap&&!limit?1:limit;
    }
    return uint8_t(limit|4u);
}
#endif
}
