// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../a08_4/channel_state.hpp"
namespace neptun_indicator::settings_validation {
// Factor repeated double operations on M0. Same conditions as channel::valid;
// host differential regression checks every field. M4 keeps reference path.
#if defined(__ARM_ARCH_6M__)
#define NEPTUN_VALIDATE_SHARED __attribute__((noipa))
#else
#define NEPTUN_VALIDATE_SHARED
#endif
NEPTUN_VALIDATE_SHARED inline bool finite(double x){return std::isfinite(x);}
NEPTUN_VALIDATE_SHARED inline bool positive(double x){return finite(x)&&x>0;}
NEPTUN_VALIDATE_SHARED inline bool nonnegative(double x){return finite(x)&&x>=0;}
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
#if defined(__ARM_ARCH_7EM__)
    return channel::valid(s,lo,hi);
#else
    return compact(s,lo,hi);
#endif
}
#undef NEPTUN_VALIDATE_SHARED
}
