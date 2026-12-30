// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "settings_validation.hpp"
#include "menu_routes.hpp"
#include "../a08_4c_f1/compact_numeric.hpp"
namespace neptun_indicator::scale_calibration {
namespace pv=neptun_indicator::presentation;
constexpr uint8_t required=32;
#if defined(NEPTUN_RF_CAL_ROLE)
constexpr int ui_hi_max=3;
#else
constexpr int ui_hi_max=30;
#endif
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline double high(const Scale& s){
#if !defined(NEPTUN_RF_CAL_ROLE) && !defined(__ARM_ARCH_6M__)
    // Match the M0 soft-double sequence on hosts with fused multiply-add.
    const volatile double width=s.step*s.segments;
    const double hi=s.low+width;
#else
    const double hi=s.low+s.step*s.segments;
#endif
#if !defined(NEPTUN_RF_CAL_ROLE)
    // LO + (HI-LO)/60*60 can reconstruct 30 a few binary64 ulps above
    // its exact legal endpoint. Canonicalize only that rounding residue;
    // direct bounds() input >30 still rejects.
    const uint64_t u=settings_validation::bits(hi);
    if(uint32_t(u>>32)==0x403e0000u&&uint32_t(u)<=8)return 30;
#endif
    return hi;
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool bounds(Scale& s,double lo,double hi){
#if defined(NEPTUN_A09_M0_NUMERIC)
#if defined(NEPTUN_RF_CAL_ROLE)
    if(!settings_validation::finite(lo)||!settings_validation::finite(hi)||
       settings_validation::ordered_less(lo,-120)||settings_validation::ordered_less(3,hi)||s.segments!=60)return false;
#else
    // Both signed binary64 bit ranges reject infinities/NaNs in addition
    // to illegal endpoints. HI>=-119 is implied by LO>=-120 and span>=1.
    // Preserve LO's old effective maximum (+2), even after raising HI.
    const uint64_t l=settings_validation::bits(lo),h=settings_validation::bits(hi);
    if(l>(l>>63?settings_validation::bits(-120):settings_validation::bits(2))||
       h>(h>>63?settings_validation::bits(-119):settings_validation::bits(ui_hi_max))||s.segments!=60)return false;
#endif
    const double span=hi-lo;
    if(settings_validation::ordered_less(span,1))return false;
#else
    if(!std::isfinite(lo)||!std::isfinite(hi)||lo<-120||hi>ui_hi_max||s.segments!=60)return false;
#if !defined(NEPTUN_RF_CAL_ROLE)
    if(lo>2)return false;
#endif
    const double span=hi-lo;
    if(span<1)return false;
#endif
    s.low=lo;s.step=span/60.0;return true;
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool apply_base(Scale& s,int16_t code){
    return bounds(s,std::max<double>(-120,0.1*code+1),std::min<double>(0,high(s)));
}
#if defined(NEPTUN_A09_M0_NUMERIC)
// Exact truncation or half-away rounding of binary64 to int32. No 64-bit
// variable shifts, float-to-int runtime import, or signed overflow.
// Both rejected input and rounded overflow leave out unchanged.
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool checked_integer(double q,bool rounded,int& out){
    static_assert(sizeof(int)==4,"UI int32 conversion");
    const uint64_t u=settings_validation::bits(q);
    const uint32_t h=uint32_t(u>>32),l=uint32_t(u);
    const int e=int((h>>20)&2047u)-1023;
    if(e>31)return false;
    uint32_t magnitude=0,increment=0;
    if(e>=0){
        const uint32_t m=(h&0xfffffu)|0x100000u;
        if(e<=20){
            const unsigned shift=20-e;
            magnitude=m>>shift;
            increment=shift?((m>>(shift-1))&1u):(l>>31);
        }else{
            const unsigned shift=e-20;
            magnitude=(m<<shift)|(l>>(32-shift));
            increment=(l>>(31-shift))&1u;
        }
    }else if(e==-1)increment=1;
    const bool negative=(h>>31)!=0;
    const uint32_t limit=negative?0x80000000u:0x7fffffffu;
    const uint32_t add=rounded?increment:0;
    if(magnitude>limit-add)return false;
    magnitude+=add;
    out=negative?(magnitude==0x80000000u?std::numeric_limits<int>::min():-int(magnitude)):int(magnitude);
    return true;
}
#endif
// Exact IEEE-754 bit limits for a defined truncation to int32.
// Positive: q < 2^31; negative: q > -(2^31+1). Reject NaN/Inf
// without software double comparisons. Same domain as the old guards.
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool checked_trunc(double q,int& out){
    static_assert(sizeof(int)==4,"UI int32 conversion");
#if defined(NEPTUN_A09_M0_NUMERIC)
    return checked_integer(q,false,out);
#else
    const uint64_t u=settings_validation::bits(q);
    if(u>=(u>>63?0xc1e0000000200000ULL:0x41e0000000000000ULL))return false;
    out=int(q);return true;
#endif
}
// UI boundary only: preserve the legacy binary64 value and exact
// half-away rounding, but do all encoder stepping and limiting in int.
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool edit_endpoint(Scale& s,bool upper,int delta){
    const double lo=s.low,hi=high(s);
#if defined(NEPTUN_A09_M0_NUMERIC)
    int v;if(!checked_integer(upper?hi:lo,true,v))return false;
#else
    const double rounded=std::round(upper?hi:lo);
    int v;if(!checked_trunc(rounded,v))return false;
#endif
    const int next=menu_routes::bounded(v,delta,upper?-119:-120,upper?ui_hi_max:2);
    return upper?bounds(s,lo,next):bounds(s,next,hi);
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool edit_squelch(double& value,int delta){
    // The stored value may be fractional in an old profile. Truncation of
    // value/5 is intentional and must not be replaced by rounding.
    const double q=value/5;
    int v;if(!checked_trunc(q,v))return false;
    value=5*menu_routes::bounded(v,delta,-24,0);return true;
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool display_db10(double value,bool rounded,int16_t& out){
#if defined(NEPTUN_A09_M0_NUMERIC)
    int v;if(!checked_integer(10*value,rounded,v)||v<INT16_MIN||v>INT16_MAX)return false;
#else
    const double q=rounded?std::round(10*value):10*value;
    int v;if(!checked_trunc(q,v)||v<INT16_MIN||v>INT16_MAX)return false;
#endif
    out=int16_t(v);return true;
}
// A stable floor at the centre of the two-cell interval, keeping HI fixed.
// (floor - low) / ((hi - low) / 60) == 2. Caller writes both scales together.
#if !defined(NEPTUN_RF_CAL_ROLE)
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool zero_two(Scale& s,int16_t code){
    if(!pv::finite(code))return false;
    // 30 * (code/10) is integral. Avoid rounding the reference before
    // checking the legal LO endpoints, including +2 at HI=8, code=22.
    const double hi=high(s);
    const double low=(double(3*code)-hi)*(1.0/29.0);
    // Reconstructing HI from step can put a legal +2 exactly one
    // binary64 ULP above the limit (e.g. original LO -115, HI +8).
    return bounds(s,settings_validation::bits(low)==0x4000000000000001ULL?2.:low,hi);
}
struct ZeroChannel {
    // Second largest of eleven whole-sweep maxima. One contaminated
    // sweep cannot set the reference even when it spans several tiles.
    // For IID continuous sweeps P(next > reference) = 2/12 (was 1/5).
    int16_t avg{},act{},top_avg{},top_act{},tile_avg{},tile_act{};
    uint8_t sweeps{};
    static constexpr uint8_t required=11;
    void reset(){
        sweeps=0;
        avg=act=top_avg=top_act=tile_avg=tile_act=INT16_MIN;
    }
#if defined(__ARM_ARCH_6M__)
    __attribute__((noipa))
#endif
    static void rank(int16_t& second,int16_t& first,int16_t& current){
        const auto v=current;
        if(v>second){
            second=v<first?v:first;
            if(v>first)first=v;
        }
        current=INT16_MIN;
    }
    bool observe(const pv::Row& row,bool wrap){
        if(sweeps==required)return true;
        if(!(row.flags&pv::Fresh)||!pv::finite(row.primary)||!pv::finite(row.secondary))return false;
        if(row.primary>tile_avg)tile_avg=row.primary;
        if(row.secondary>tile_act)tile_act=row.secondary;
        if(wrap){
            rank(avg,top_avg,tile_avg);
            rank(act,top_act,tile_act);
            ++sweeps;
        }
        return true;
    }
    bool ready()const{return sweeps==required;}
};
static_assert(sizeof(ZeroChannel)==14,"bounded rank state per channel");
template<unsigned N> struct ZeroRun {
    static_assert(N>0&&N<=8,"one bit per channel");
    enum State : uint8_t { Idle, Collect, Retry, Ready };
    ZeroChannel channels[N]{};
    State state{};
    uint8_t remaining{};
    bool active()const{return state!=Idle;}
    void start(){
        for(auto& z:channels)z.reset();
        remaining=(1u<<N)-1;state=Collect;
    }
    State stop(){const auto result=state;state=Idle;return result;}
    // The remaining mask is no longer needed once a retry is latched.
    void retry(size_t j,bool timeout){remaining=uint8_t(j)|(timeout?128:0);state=Retry;}
    unsigned failed_channel()const{return remaining&7;}
    bool timed_out()const{return remaining&128;}
    bool capture(size_t j,const pv::Row& row,bool wrap,bool timeout){
        if(state!=Collect)return false;
        if(timeout||!channels[j].observe(row,wrap)){retry(j,timeout);return false;}
        if(channels[j].ready())remaining&=uint8_t(~(1u<<j));
        if(!remaining)state=Ready;
        return state==Collect;
    }
};

#endif
// Explicitly accepted only after user-confirmed terminated run. Max of
// consecutive observed blocks, not a claimed universal receiver noise floor.
struct Noise {
    int16_t avg{},act{};
    uint8_t count{};
    void reset(){count=0;}
#if defined(__ARM_ARCH_6M__)
    __attribute__((noipa))
#endif
    void observe(int16_t a,int16_t b,bool valid){
        if(!valid||!pv::finite(a)||!pv::finite(b)){reset();return;}
        if(!count||a>avg)avg=a;
        if(!count||b>act)act=b;
        if(count<required)++count;
    }
    bool ready()const{return count>=required;}
#if defined(__ARM_ARCH_6M__)
    __attribute__((noipa))
#endif
    bool apply(channel::Settings& s)const{
        if(!ready()||s.mode!=channel::Mode::Manual)return false;
        auto a=s.avg_scale,b=s.act_scale;
        if(!apply_base(a,avg)||!apply_base(b,act))return false;
        s.avg_scale=a;s.act_scale=b;return true;
    }
};
}
