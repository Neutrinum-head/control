// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Laboratory-only, nominal centered single-tile band selection. Reuses the
// F7 FFT. Finite block circular filtering; no claim of calibrated RF edges.
#include "../a08_3/block_moments.hpp"
#include "band_plan.hpp"
#include "rf_diag.hpp"
#include "../../a04_f7/measurement_core.hpp"
namespace neptun_indicator::band_moments {
namespace bm=neptun_indicator::bounded;
namespace fft=neptun_measure_core;
constexpr unsigned n=2048;
constexpr uint32_t fs=20000000,nominal_width=10000000;
struct Workspace {fft::Complex bins[n];};
inline bool supported(uint64_t width){return width>=((fs+n-1)/n)&&width<=nominal_width;}
template<class Reader>
bool measure(Workspace& ws,Reader read,uint64_t width,bm::Block& out,int32_t center_bin=0,uint32_t* rail_count=nullptr,uint32_t rate=fs,rf_diag::Stats* diag=nullptr){
    if(rail_count)*rail_count=0;
    if((rate!=5000000&&rate!=10000000&&rate!=fs)||width<(rate+n-1)/n||width>rate/2||center_bin<-256||center_bin>256)return false;
    uint32_t rails=0;
    for(unsigned i=0;i<n;++i){
        const auto v=read(i);
        if(v.i==-128||v.i==127||v.q==-128||v.q==127)++rails;
        if(diag){const uint32_t p=uint32_t(int(v.i)*v.i+int(v.q)*v.q);
            diag->sum_i+=v.i;diag->sum_q+=v.q;diag->sum_power+=p;
            if(p>diag->peak_power)diag->peak_power=p;}
        ws.bins[i]={float(v.i),float(v.q)};
    }
    if(rail_count)*rail_count=rails;
    if(diag){diag->rails=rails;diag->rate=rate;}
    if(rails||!fft::fft(ws.bins,n))return false;
    for(unsigned i=0;i<n;++i){
        const int32_t bin=i<n/2?int32_t(i):int32_t(i)-int32_t(n);
        const int32_t delta=bin-center_bin;
        const unsigned distance=unsigned(delta<0?-delta:delta);
        if(uint64_t(2)*distance*rate>width*n)ws.bins[i]={0,0};
        else ws.bins[i]=std::conj(ws.bins[i]);
    }
    if(!fft::fft(ws.bins,n))return false;
    bm::Block b{};b.count=n;
    for(unsigned i=0;i<n;++i){
        const auto v=ws.bins[i]/float(n);
        const float p=std::norm(v);
        if(!std::isfinite(p)||p<0||p>bm::max_power)return false;
        const uint32_t power=uint32_t(p+0.5f);
        uint32_t q=0;
        if(!bm::envelope_q4<bm::Path::FloatCorrected>(power,q))return false;
        b.sum_power+=power;b.sum_q4+=q;b.sum_q4_squared+=uint64_t(q)*q;
        if(power>b.peak_power)b.peak_power=power;
    }
    if(!bm::valid(b))return false;
    out=b;return true;
}
}
