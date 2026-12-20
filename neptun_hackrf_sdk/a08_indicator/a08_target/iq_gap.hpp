// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

namespace neptun_indicator::iq_gap {
struct Run {
    uint32_t previous{};
    uint16_t max_tagged{};
    bool seen{};

    // Same 1 ms M0 clock for distinct accepted physical sources; arithmetic
    // is wrap-safe for intervals shorter than a full counter cycle.
    void accept(uint32_t tick){
        if(seen){
            const uint32_t gap=tick-previous;
            const auto tagged=gap>=65534u?65535u:gap+1u;
            if(tagged>max_tagged)max_tagged=uint16_t(tagged);
        }
        previous=tick;
        seen=true;
    }
};
}
