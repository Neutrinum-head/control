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
inline bool supported(uint64_t width,Config c){
    if(!valid(c))return false;
    const auto fs=sample_rate(c);
    return width>=(fs+2047)/2048&&width<=(c.dc==2?fs/5:fs/2);
}
inline int32_t shift(uint64_t start,uint64_t stop,Config c={}){
    if(c.dc!=2||start>=stop||stop>max_hz||!supported(stop-start,c))return 0;
    const uint64_t center=start+(stop-start)/2;
    return center>=sample_rate(c)/8?offset_bins:-offset_bins;
}
inline uint64_t tune(uint64_t start,uint64_t stop,Config c={}){
    const uint64_t center=start+(stop-start)/2;
    const int32_t bins=shift(start,stop,c);
    const auto offset=sample_rate(c)/8;
    return bins>0?center-offset:bins<0?center+offset:center;
}
}
