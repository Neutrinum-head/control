// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

namespace neptun_indicator::iq_gap {
struct Run {
    uint64_t source_us{};
    uint32_t id{}, max_gap_us{}, max_age_us{}, intervals{}, above_30ms{};

    static constexpr uint32_t capped(uint64_t n) {
        return n > UINT32_MAX ? UINT32_MAX : uint32_t(n);
    }
    static constexpr uint32_t sum(uint32_t a, uint32_t b) {
        return a > UINT32_MAX-b ? UINT32_MAX : a+b;
    }
    void accept(uint32_t source_id,uint64_t stamp,uint64_t collected) {
        if(!source_id||stamp>collected)return;
        const auto age=capped(collected-stamp);
        if(age>max_age_us)max_age_us=age;
        if(source_id==id||(id&&stamp<source_us))return;
        if(id){
            const auto gap=capped(stamp-source_us);
            if(gap>max_gap_us)max_gap_us=gap;
            if(intervals!=UINT32_MAX){
                ++intervals;
                if(gap>30000u)++above_30ms;
            }
        }
        id=source_id;
        source_us=stamp;
    }
};
}
