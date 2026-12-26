// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Same exact geometry for plan admission and actual IQ processing.
#include "adaptive_noise.hpp"
namespace neptun_indicator::spectral_reference {
namespace an=adaptive_noise;
struct Selection {
    uint8_t left[an::cells],right[an::cells],lm{},rm{};
};
// Exact coordinates in units of Hz*256. Usable width must be qualified
// upstream for the physical RF/FPGA response; not inferred from Fs.
inline bool select(uint32_t rate,uint32_t usable,int32_t channel_lo,int32_t channel_hi,Selection& out){
    out={};
    if((rate!=5000000&&rate!=10000000&&rate!=20000000)||!usable||usable>rate||
       channel_lo>=channel_hi||channel_lo< -int32_t(usable/2)||channel_hi>int32_t(usable/2))return false;
    // All three supported rates divide by 64 exactly. Scale the old
    // Hz*256 coordinates by 1/64 without rounding; 32-bit signed
    // bounds are < 41 million. No software 64-bit multiply in this loop.
    const int32_t step=int32_t(rate/64),edge=int32_t(usable)*2;
    const int32_t left_edge=channel_lo*4-3*step,right_edge=channel_hi*4+3*step;
    // The entire admissible bin interval is symmetric about DC.
    const int32_t limit=(edge-step)/step;
    if(edge<step)return false;
    // Reflect the right side around DC, use the same floor and
    // descending-bin loop on both sides. Jump directly to the nearest
    // eligible bin, not a search over 256 possible coordinates.
    for(unsigned side=0;side<2;++side){
        const int32_t boundary=side?-right_edge:left_edge;
        int32_t k=boundary>=0?boundary/step:-((-boundary+step-1)/step);
        if(k>limit)k=limit;
        auto* bins=side?out.right:out.left;
        unsigned n=0;
        while(k>=-limit&&n<an::cells){
            if(k>=-2&&k<=2){k=-3;continue;}
            bins[n++]=uint8_t(128+(side?-k:k));
            --k;
        }
        (side?out.rm:out.lm)=uint8_t((1u<<n)-1u);
    }
    return out.lm>=7&&out.rm>=7;
}
// Plan admission needs only the exact predicate, not bin indices.
// The eligible interval is [-limit,limit] excluding [-2,2].
// Its third smallest eligible bin is 3 for limit=4, otherwise
// 2-limit for limit>=5. With limit<4 there cannot be three bins.
// Compare integer boundaries to that bin; no rounded division on
// either side and no writes to temporary selection arrays.
inline bool enough_sides(uint32_t rate,uint32_t usable,int32_t lo,int32_t hi){
    if((rate!=5000000&&rate!=10000000&&rate!=20000000)||!usable||usable>rate||
       lo>=hi||lo< -int32_t(usable/2)||hi>int32_t(usable/2))return false;
    const int32_t step=int32_t(rate/64),edge=int32_t(usable)*2;
    if(edge<5*step)return false;
    const int32_t limit=(edge-step)/step;
    const int32_t third=(limit==4?3:2-limit)*step;
    return lo*4-3*step>=third&&-hi*4-3*step>=third;
}
inline bool enough_band(uint32_t rate,uint32_t usable,uint32_t width,int32_t shift){
    const int32_t center=shift>0?int32_t(rate/8):shift<0?-int32_t(rate/8):0;
    return enough_sides(rate,usable,center-int32_t(width/2),center+int32_t((width+1)/2));
}
inline bool select_band(uint32_t rate,uint32_t usable,uint32_t width,int32_t shift,Selection& out){
    const int32_t center=shift>0?int32_t(rate/8):shift<0?-int32_t(rate/8):0;
    return select(rate,usable,center-int32_t(width/2),center+int32_t((width+1)/2),out);
}
}
