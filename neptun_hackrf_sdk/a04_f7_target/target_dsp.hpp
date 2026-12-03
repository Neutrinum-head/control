// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "measurement_core.hpp"
#include "windowed_spectrum.hpp"
namespace neptun_target {
using namespace neptun_measure_core;
struct Workspace { Complex work[max_fft]; float power[max_fft]; };
static_assert(sizeof(Workspace)==24576,"F7 bounded workspace");
template<class Sample,class Native>
bool acquire(Workspace& ws,neptun_dsp::Block& legacy,neptun_dsp::Power& legacy_power,
             uint8_t (&out)[max_fft],const neptun_config_wire::Request& r,
             Sample sample,Native native){
    if(!neptun_config_wire::valid(r)||r.page)return false;
    const unsigned n=neptun_config_wire::size(r);
    const unsigned base=2048u-n*r.blocks;
    if(n==256&&r.window<2){
        neptun_window::measure(legacy,legacy_power,r.blocks,r.window!=0,
            [&](unsigned j,unsigned i){return sample(base+j*256u+i);},native);
        for(unsigned i=0;i<256;++i)out[i]=neptun_dsp::quantize(legacy_power[i]);
        return true;
    }
    const auto w=static_cast<Window>(r.window);
    WindowInfo info{};
    if(!window_info(n,20000000u,w,info))return false;
    for(unsigned i=0;i<n;++i)ws.power[i]=0;
    const float scale=float(1.0/info.sum);
    for(unsigned j=0;j<r.blocks;++j){
        for(unsigned i=0;i<n;++i)
            ws.work[i]=sample(base+j*n+i)*float(weight(w,i,n));
        if(!fft(ws.work,n))return false;
        for(unsigned k=0;k<n;++k){
            const auto v=ws.work[(k+n/2)%n]*scale;
            ws.power[k]+=v.real()*v.real()+v.imag()*v.imag();
        }
    }
    for(unsigned k=0;k<n;++k)out[k]=neptun_dsp::quantize(ws.power[k]/float(r.blocks));
    return true;
}
}
