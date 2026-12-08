// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Reuse the existing SPECTRUM Hann/linear-power path with caller-owned
// scratch space. No radio ownership, retune, extra capture or FFT copy.
#include "../../a04_f6/windowed_spectrum.hpp"
#include "rf_observation.hpp"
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
       channel_lo>=channel_hi||int64_t(channel_lo)*2< -int64_t(usable)||int64_t(channel_hi)*2>usable)return false;
    const int64_t lo=int64_t(channel_lo)*256,hi=int64_t(channel_hi)*256;
    unsigned l=0,r=0;
    for(unsigned j=0;j<256;++j){
        // Start nearest the channel on each side, moving outward.
        const unsigned k=255-j;
        const int64_t x=(int64_t(k)-128)*rate;
        const int64_t y=(int64_t(j)-128)*rate;
        const int64_t guard=3*int64_t(rate);
        if(l<an::cells&&x<=lo-guard&&2*(x-rate)>=-int64_t(usable)*256&&
           2*(x+rate)<=int64_t(usable)*256&&(k<126||k>130)){
            out.left[l]=uint8_t(k);out.lm|=uint8_t(1u<<l++);
        }
        if(r<an::cells&&y>=hi+guard&&2*(y-rate)>=-int64_t(usable)*256&&
           2*(y+rate)<=int64_t(usable)*256&&(j<126||j>130)){
            out.right[r]=uint8_t(j);out.rm|=uint8_t(1u<<r++);
        }
    }
    return l>=3&&r>=3;
}
// Hann coefficients in existing SPECTRUM are scaled to coherent gain 1.
// For white noise, per-bin power / (1.5*Fs/256) is density, dBFS/Hz
// when the caller's IQ samples are normalized by 128. No display quantize.
template<class Convert>
an::Estimate density(const neptun_dsp::Power& power,const Selection& s,uint32_t rate,
                    bool qualified,Convert convert){
    if(!qualified||!rate)return {an::Status::Invalid,an::unavailable};
    int16_t left[an::cells]{},right[an::cells]{};
    uint8_t lm=s.lm,rm=s.rm;
    const float inv_enbw=256.0f/(1.5f*float(rate));
    for(unsigned i=0;i<an::cells;++i){
        if((lm&(1u<<i))&&!convert(power[s.left[i]]*inv_enbw,left[i]))lm&=uint8_t(~(1u<<i));
        if((rm&(1u<<i))&&!convert(power[s.right[i]]*inv_enbw,right[i]))rm&=uint8_t(~(1u<<i));
    }
    return an::estimate(left,lm,right,rm,true);
}
template<class Reader,class Transform,class Convert>
an::Estimate measure(neptun_dsp::Block& work,neptun_dsp::Power& power,
                    const Selection& s,uint32_t rate,bool qualified,Reader read,Transform transform,Convert convert){
    if(!qualified)return {an::Status::Invalid,an::unavailable};
    // All eight windows come from the existing 2048 IQ samples.
    neptun_window::measure(work,power,8,true,[&](unsigned j,unsigned k){return read(j*256+k);},transform);
    return density(power,s,rate,true,convert);
}
}
