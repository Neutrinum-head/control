// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
namespace neptun_indicator::band_plan {
// Config, max_width(), min_width(), effective() are defined by band_plan.hpp.
// The existing preferred rate is a ceiling for a whole MANUAL channel.
// Other modes, tiled scans and RF-CAL preserve the original policy.
inline Config effective_visit(uint64_t width,Config c,bool whole_manual){
    c=effective(width,c);
#if defined(NEPTUN_RF_CAL_ROLE)
    (void)whole_manual;
#else
    if(whole_manual&&width>=min_width(c)&&width<=max_width(c)){
        while(c.rate<2){
            auto lower=c;++lower.rate;
            if(width>max_width(lower))break;
            c=lower;
        }
    }
#endif
    return c;
}
}
