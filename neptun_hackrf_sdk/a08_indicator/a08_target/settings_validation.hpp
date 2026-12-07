// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../a08_4/channel_state.hpp"
#include <cstring>
namespace neptun_indicator::settings_validation {
// Factor repeated double operations on M0. Same conditions as channel::valid;
// host differential regression checks every field on both target cores.
#if defined(__ARM_ARCH_6M__) || defined(__ARM_ARCH_7EM__)
#define NEPTUN_VALIDATE_SHARED __attribute__((noipa))
#else
#define NEPTUN_VALIDATE_SHARED
#endif
static_assert(sizeof(double)==8&&std::numeric_limits<double>::is_iec559,"binary64 classification");
inline uint64_t bits(double x){uint64_t u;std::memcpy(&u,&x,sizeof u);return u;}
NEPTUN_VALIDATE_SHARED inline bool finite(double x){
    return (bits(x)&0x7ff0000000000000ULL)!=0x7ff0000000000000ULL;
}
NEPTUN_VALIDATE_SHARED inline bool positive(double x){
    const uint64_t u=bits(x);
    return u!=0&&u<0x7ff0000000000000ULL;
}
NEPTUN_VALIDATE_SHARED inline bool nonnegative(double x){
    const uint64_t u=bits(x);
    return u<0x7ff0000000000000ULL||u==0x8000000000000000ULL;
}
NEPTUN_VALIDATE_SHARED inline bool pair(double a,double b){return positive(a)&&positive(b);}
NEPTUN_VALIDATE_SHARED inline bool scale(const Scale& s){
    return s.segments&&finite(s.low)&&positive(s.step)&&nonnegative(s.hysteresis)&&
        s.hysteresis<=1&&finite(s.low+s.step*double(s.segments));
}
NEPTUN_VALIDATE_SHARED inline bool compact(const channel::Settings& s,neptun_core::Hz lo,neptun_core::Hz hi){
    const auto& t=s.tone_scale;
    return s.profile_generation&&s.id&&s.max_age_us&&neptun_core::valid_range(s.range,lo,hi)&&
        (s.mode==channel::Mode::Manual||s.mode==channel::Mode::Auto||s.mode==channel::Mode::Guard)&&
        pair(s.response.avg.attack,s.response.avg.release)&&pair(s.response.act.attack,s.response.act.release)&&
        pair(s.background.rise,s.background.fall)&&positive(s.comparison.threshold_db)&&
        nonnegative(s.comparison.hysteresis_db)&&s.comparison.hysteresis_db<s.comparison.threshold_db&&
        nonnegative(s.peak.hold)&&positive(s.peak.release)&&scale(s.avg_scale)&&scale(s.act_scale)&&
        finite(t.low)&&finite(t.high)&&t.high>t.low&&finite(t.high-t.low)&&
        positive(t.min_hz)&&finite(t.max_hz)&&t.max_hz>=t.min_hz&&finite(t.squelch);
}
NEPTUN_VALIDATE_SHARED inline bool valid(const channel::Settings& s,neptun_core::Hz lo,neptun_core::Hz hi){
    return compact(s,lo,hi);
}
#undef NEPTUN_VALIDATE_SHARED
}
