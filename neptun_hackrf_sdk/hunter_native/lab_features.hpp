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
struct Region { unsigned first,last; };
struct Measurement { unsigned peak,width; uint8_t level,background; };
struct FrameAssessment {
    Background background;
    unsigned first,end,gate;
};
// Nominal laboratory FFT observations; median assumes background occupies
// enough reference bins. Not calibrated noise power or a CFAR guarantee.
inline bool assess_frame(const uint8_t* bins,unsigned size,unsigned ref_first,unsigned ref_end,
                         unsigned first,unsigned end,uint8_t delta_db,FrameAssessment& out){
    out={{0,BackgroundState::Invalid},first,end,0};
    auto& bg=out.background;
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
    out.gate=median+delta_db;
    if(out.gate>80){bg.state=BackgroundState::HeadroomLimited;return true;}
    bg.state=median?BackgroundState::Nominal:BackgroundState::FloorLimited;
    return true;
}
// Only valid observations from assess_frame can enter this iterator.
// Candidate boundaries are not a signal identity or modulation classification.
template<class Sink>
bool detect_regions(const uint8_t* bins,unsigned size,const FrameAssessment& a,Sink sink){
    if(!bins||a.first>a.end||a.end>size||a.background.state==BackgroundState::Invalid)return false;
    if(a.background.state==BackgroundState::NoBins||a.background.state==BackgroundState::HeadroomLimited)return true;
    if(!a.gate||a.gate>80||a.gate<=a.background.code)return false;
    unsigned i=a.first;
    while(i<a.end){
        if(bins[i]<a.gate){++i;continue;}
        const unsigned start=i;
        while(i<a.end&&bins[i]>=a.gate)++i;
        if(!sink(Region{start,i}))return false;
    }
    return true;
}
// Nominal peak and above-threshold width only; no calibrated RF power.
inline bool measure_region(const uint8_t* bins,unsigned size,const FrameAssessment& a,
                           Region r,Measurement& out){
    if(!bins||a.end>size||r.first<a.first||r.first>=r.last||r.last>a.end||
       !a.gate||a.gate>80||a.gate<=a.background.code||
       (a.background.state!=BackgroundState::Nominal&&a.background.state!=BackgroundState::FloorLimited))return false;
    unsigned peak=r.first;
    for(unsigned i=r.first;i<r.last;++i){
        if(bins[i]<a.gate||bins[i]>80)return false;
        if(bins[i]>bins[peak])peak=i;
    }
    out={peak,r.last-r.first,bins[peak],a.background.code};
    return true;
}
// Spectral morphology is intentionally distinct from modulation; AM/FM/NFM
// are not inferred from these measurements.
inline Shape classify_shape(const FrameAssessment& a,Region r,const Measurement& m){
    if(r.first>=r.last||r.first<=a.first||r.last>=a.end||
       m.peak<r.first||m.peak>=r.last||m.width!=r.last-r.first||m.level>=80)
        return Shape::Unknown;
    return m.width<=2?Shape::Narrow:Shape::Broad;
}
}
