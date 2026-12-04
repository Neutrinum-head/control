// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
namespace neptun_indicator::band_plan {
constexpr uint64_t max_hz=7000000000ULL;
constexpr int32_t offset_hz=2500000;
constexpr int32_t offset_bins=256;
inline int32_t shift(uint64_t start,uint64_t stop){
    if(start>=stop||stop>max_hz||stop-start>4000000)return 0;
    const uint64_t center=start+(stop-start)/2;
    return center>=uint64_t(offset_hz)?offset_bins:-offset_bins;
}
inline uint64_t tune(uint64_t start,uint64_t stop){
    const uint64_t center=start+(stop-start)/2;
    const int32_t bins=shift(start,stop);
    return bins>0?center-offset_hz:bins<0?center+offset_hz:center;
}
}
