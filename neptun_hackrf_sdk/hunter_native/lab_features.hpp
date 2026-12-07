// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
#include <stddef.h>
namespace hunter_bench {
constexpr uint8_t default_delta_db=15;
constexpr bool valid_delta(unsigned d){return d>=1&&d<=80;}
enum class Shape:uint8_t { Unknown, Narrow, Broad };
enum class BackgroundState:uint8_t { Invalid, NoBins, Nominal, FloorLimited, HeadroomLimited };
struct Background { uint8_t code; BackgroundState state; };
struct Feature { unsigned first,last,peak; uint8_t level,background; Shape shape; };
// Nominal laboratory FFT observations; median assumes background occupies
// enough reference bins. Not calibrated noise power or a CFAR guarantee.
template<class Sink>
bool relative_features(const uint8_t* bins,unsigned size,unsigned ref_first,unsigned ref_end,
                       unsigned first,unsigned end,uint8_t delta_db,Background& bg,Sink sink){
    bg={0,BackgroundState::Invalid};
    if(!bins||ref_first>=ref_end||ref_end>size||first<ref_first||first>end||
       end>ref_end||ref_end-ref_first>65535u||!valid_delta(delta_db))return false;
    for(unsigned i=0;i<size;++i)if(bins[i]>80)return false;
    if(first==end){bg.state=BackgroundState::NoBins;return true;}
    uint16_t histogram[81]{};
    for(unsigned i=ref_first;i<ref_end;++i)++histogram[bins[i]];
    const unsigned rank=(ref_end-ref_first-1u)/2u;
    unsigned n=0,median=0;
    for(;median<=80;++median){n+=histogram[median];if(n>rank)break;}
    if(median>80)return false;
    bg.code=uint8_t(median);
    const unsigned gate=median+delta_db;
    if(gate>80){bg.state=BackgroundState::HeadroomLimited;return true;}
    bg.state=median?BackgroundState::Nominal:BackgroundState::FloorLimited;
    unsigned i=first;
    while(i<end){
        if(bins[i]<gate){++i;continue;}
        const unsigned start=i;unsigned peak=i;
        while(i<end&&bins[i]>=gate){
            if(bins[i]>bins[peak])peak=i;
            ++i;
        }
        const unsigned width=i-start;
        const Shape shape=(start==first||i==end||bins[peak]==80)?Shape::Unknown:
                           width<=2?Shape::Narrow:Shape::Broad;
        if(!sink(Feature{start,i,peak,bins[peak],bg.code,shape})){
            bg.state=BackgroundState::Invalid;return false;
        }
    }
    return true;
}
}
