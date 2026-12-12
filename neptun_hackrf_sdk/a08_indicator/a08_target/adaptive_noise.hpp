// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
namespace neptun_indicator::adaptive_noise {
// Signed tenths of dBFS/Hz, or integrated dBFS after ENBW correction.
// Upstream spectral estimator must supply qualified normalized cells.
// No automatic declaration of "noise only" from a uniformly occupied band.
constexpr int16_t unavailable=-32768;
constexpr unsigned cells=8;
enum class Status:uint8_t {Ready,Insufficient,Disagreement,Invalid};
struct Estimate {Status status;int16_t density;};
inline bool density_valid(int16_t x){return x>=-2000&&x<=100;}
inline bool median(const int16_t (&input)[cells],uint8_t mask,int16_t& out){
    int16_t ordered[cells];unsigned n=0;
    for(unsigned i=0;i<cells;++i){
        if(!(mask&(1u<<i)))continue;
        if(!density_valid(input[i]))return false;
        unsigned j=n++;
        while(j&&ordered[j-1]>input[i]){ordered[j]=ordered[j-1];--j;}
        ordered[j]=input[i];
    }
    if(n<3)return false;
    out=int16_t((int(ordered[(n-1)/2])+ordered[n/2])/2);
    return true;
}
inline Estimate estimate(const int16_t (&left)[cells],uint8_t lm,
                         const int16_t (&right)[cells],uint8_t rm,
                         bool same_capture_context,unsigned tolerance_db10=60){
    if(!same_capture_context||!tolerance_db10||tolerance_db10>300)return {Status::Invalid,unavailable};
    int16_t a,b;
    if(!median(left,lm,a)||!median(right,rm,b))return {Status::Insufficient,unavailable};
    const unsigned difference=unsigned(a>b?a-b:b-a);
    if(difference>tolerance_db10)return {Status::Disagreement,unavailable};
    return {Status::Ready,int16_t((int(a)+b)/2)};
}
inline bool excess(Estimate floor,int16_t total_db10,int16_t enbw_db10,int16_t& out){
    if(floor.status!=Status::Ready||!density_valid(floor.density)||
       total_db10<-1600||total_db10>31||enbw_db10<0||enbw_db10>900)return false;
    // 10*log10(ENBW in Hz) already qualified upstream. Never use nominal
    // bandwidth in place of ENBW, or compare samples with different gain.
    out=int16_t(int(total_db10)-int(floor.density)-int(enbw_db10));return true;
}
}
