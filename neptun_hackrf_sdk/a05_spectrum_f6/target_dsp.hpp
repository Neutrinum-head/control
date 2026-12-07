// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "measurement_core.hpp"
#include "windowed_spectrum_f6.hpp"
namespace neptun_target {
using namespace neptun_measure_core;
// Fixed phase grid covers every supported FFT size (256..2048).
// Fold to [0,pi/2]; the degree-12 Taylor polynomial is evaluated in float.
// The double-precision reference remains in measurement_core.hpp for tests.
inline float phase_cos(unsigned p){
    p&=2047u;
    if(p>1024u)p=2048u-p;
    const bool neg=p>512u;
    if(neg)p=1024u-p;
    const float x=float(p)*0x1.921fb6p-9f;
    const float z=x*x;
    const float v=1.0f+z*(-0.5f+z*(0.0416666666667f+z*(-0.00138888888889f+z*(0.0000248015873016f+z*(-0.00000027557319224f+z*0.000000002087675699f)))));
    return neg?-v:v;
}
inline float window_weight(unsigned w,unsigned p){
    if(!w)return 1.0f;
    const float c=phase_cos(p);
    if(w==1)return 0.5f-0.5f*c;
    return 0.21557895f-0.41663158f*c+0.277263158f*phase_cos(2*p)-0.083578947f*phase_cos(3*p)+0.006947368f*phase_cos(4*p);
}
// Single-precision rounded reference roots for the same radix-2 FFT.
// Keep original butterfly and phase accumulation order.
static constexpr float roots[][2]={
    {-0x1.000000p+0f, -0x1.1a6264p-53f},
    {0x1.1a6264p-54f, -0x1.000000p+0f},
    {0x1.6a09e6p-1f, -0x1.6a09e6p-1f},
    {0x1.d906bcp-1f, -0x1.87de2ap-2f},
    {0x1.f6297cp-1f, -0x1.8f8b84p-3f},
    {0x1.fd88dap-1f, -0x1.917a6cp-4f},
    {0x1.ff621ep-1f, -0x1.91f660p-5f},
    {0x1.ffd886p-1f, -0x1.921560p-6f},
    {0x1.fff622p-1f, -0x1.921d20p-7f},
    {0x1.fffd88p-1f, -0x1.921f10p-8f},
    {0x1.ffff62p-1f, -0x1.921f8cp-9f},
};
inline bool fft_target(Complex* x,unsigned n){
    if(!x||!valid_size(n))return false;
    for(unsigned i=1,j=0;i<n;++i){
        unsigned bit=n>>1;
        for(;j&bit;bit>>=1)j^=bit;
        j^=bit;
        if(i<j){const auto t=x[i];x[i]=x[j];x[j]=t;}
    }
    for(unsigned len=2,k=0;len<=n;len<<=1,++k){
        const Complex root(roots[k][0],roots[k][1]);
        for(unsigned i=0;i<n;i+=len){
            Complex phase(1,0);
            for(unsigned j=0;j<len/2;++j){
                const auto u=x[i+j],v=x[i+j+len/2]*phase;
                x[i+j]=u+v;x[i+j+len/2]=u-v;phase*=root;
            }
        }
    }
    return true;
}
struct Workspace {
    Complex work[max_fft];float power[max_fft];float weights[max_fft];
    unsigned cached_n{0},cached_window{0};
    void prepare(unsigned n,unsigned w){
        if(cached_n==n&&cached_window==w)return;
        for(unsigned i=0;i<n;++i)weights[i]=window_weight(w,i*(2048u/n));
        cached_n=n;cached_window=w;
    }
};
static_assert(sizeof(Workspace)==32776,"F4 bounded workspace");
struct NoPrefetch {bool operator()(unsigned)const{return true;}};
struct NoProgress {void operator()()const{}};
template<class Sample,class Native,class Recapture,class Before=NoPrefetch,class Progress=NoProgress>
bool acquire(Workspace& ws,neptun_dsp::Block& legacy,neptun_dsp::Power& legacy_power,
             uint8_t (&out)[max_fft],const neptun_config_wire::Request& r,
             Sample sample,Native native,Recapture recapture,Before before={},Progress progress={}){
    if(!neptun_config_wire::valid(r)||r.page)return false;
    const unsigned n=neptun_config_wire::size(r);
    const bool separate=n*r.blocks>2048u;
    const unsigned base=separate?2048u-n:2048u-n*r.blocks;
    if(n==256&&r.window<2){
        neptun_window::measure(legacy,legacy_power,r.blocks,r.window!=0,
            [&](unsigned j,unsigned i){return sample(base+j*256u+i);},
            [&](neptun_dsp::Block& b){progress();native(b);progress();});
        for(unsigned i=0;i<256;++i){if(!(i&31u))progress();out[i]=neptun_dsp::quantize(legacy_power[i]);}
        return true;
    }
    ws.prepare(n,r.window);
    for(unsigned i=0;i<n;++i)ws.power[i]=0;
    // Periodic cosine harmonics sum to zero at all supported N.
    // Coherent gain is N times the constant coefficient of each window.
    const float scale=1.0f/(float(n)*(r.window==0?1.0f:r.window==1?0.5f:0.21557895f));
    for(unsigned j=0;j<r.blocks;++j){
        if(separate&&j&&!recapture())return false;
        if(!before(j))return false;
        const unsigned first=base+(separate?0u:j*n);
        for(unsigned i=0;i<n;++i)
            ws.work[i]=sample(first+i)*ws.weights[i];
        progress();if(!fft_target(ws.work,n))return false;progress();
        for(unsigned k=0;k<n;++k){
            if(!(k&63u))progress();
            const auto v=ws.work[(k+n/2)%n]*scale;
            ws.power[k]+=v.real()*v.real()+v.imag()*v.imag();
        }
    }
    for(unsigned k=0;k<n;++k){if(!(k&31u))progress();out[k]=neptun_dsp::quantize(ws.power[k]/float(r.blocks));}
    return true;
}
}
