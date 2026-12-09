// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "measurement_core.hpp"
#include "windowed_spectrum_f6.hpp"
#include "spec_an_dsp.hpp" // pinned Mayhem, no new library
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
// Keep original butterfly and per-stage phase recurrence; share each
// coefficient across independent butterfly groups.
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
        Complex phase(1,0);
        for(unsigned j=0;j<len/2;++j){
            for(unsigned i=j;i<n;i+=len){
                const auto u=x[i],v=x[i+len/2]*phase;
                x[i]=u+v;x[i+len/2]=u-v;
            }
            phase*=root;
        }
    }
    return true;
}
// Integer display quantization has only 80 half-dB decision boundaries.
// Avoid per-bin logarithms, retaining the original function close to
// either boundary where floating-point rounding can change the result.
static constexpr float level_threshold[80]={
    1.122018478e-8f, 1.412537554e-8f, 1.778279390e-8f, 2.238721208e-8f, 2.818382860e-8f,
    3.548133876e-8f, 4.466835790e-8f, 5.623413202e-8f, 7.079457731e-8f, 8.912509486e-8f,
    1.122018460e-7f, 1.412537500e-7f, 1.778279426e-7f, 2.238721208e-7f, 2.818382825e-7f,
    3.548133805e-7f, 4.466836003e-7f, 5.623413131e-7f, 7.079457873e-7f, 8.912509202e-7f,
    1.122018489e-6f, 1.412537586e-6f, 1.778279398e-6f, 2.238721208e-6f, 2.818382882e-6f,
    3.548133918e-6f, 4.466835890e-6f, 5.623413472e-6f, 7.079457646e-6f, 8.912509657e-6f,
    1.122018421e-5f, 1.412537586e-5f, 1.778279329e-5f, 2.238721208e-5f, 2.818382927e-5f,
    3.548133827e-5f, 4.466835890e-5f, 5.623413381e-5f, 7.079458010e-5f, 8.912509657e-5f,
    1.122018439e-4f, 1.412537531e-4f, 1.778279402e-4f, 2.238721208e-4f, 2.818382927e-4f,
    3.548133827e-4f, 4.466835817e-4f, 5.623413017e-4f, 7.079457864e-4f, 8.912509657e-4f,
    1.122018439e-3f, 1.412537531e-3f, 1.778279431e-3f, 2.238721121e-3f, 2.818383044e-3f,
    3.548133885e-3f, 4.466835875e-3f, 5.623413250e-3f, 7.079457864e-3f, 8.912509307e-3f,
    1.122018415e-2f, 1.412537508e-2f, 1.778279431e-2f, 2.238721214e-2f, 2.818382904e-2f,
    3.548133746e-2f, 4.466835782e-2f, 5.623413250e-2f, 7.079457492e-2f, 8.912509680e-2f,
    1.122018471e-1f, 1.412537545e-1f, 1.778279394e-1f, 2.238721102e-1f, 2.818382978e-1f,
    3.548133969e-1f, 4.466835856e-1f, 5.623413324e-1f, 7.079457641e-1f, 8.912509084e-1f,
};
inline uint8_t quantize_target(float p){
    if(!(p>1e-8f))return 0;
    if(p>=1.0f)return 80;
    unsigned lo=0,hi=80;
    while(lo<hi){
        const unsigned mid=(lo+hi)>>1;
        if(p<level_threshold[mid])hi=mid;else lo=mid+1;
    }
    // +/-0.1% guard (~0.00435 dB), deliberately wider than float/log
    // roundoff; use original rounding for all values within it.
    if((lo&&p<=level_threshold[lo-1]*1.001f)||
       (lo<80&&p>=level_threshold[lo]*0.999f))
        return neptun_dsp::quantize(p);
    return uint8_t(lo);
}
// Reuse Mayhem's actual FFT (radix-4 first pass, quarter-wave table,
// direct float butterflies). Keep NEPTUN time-domain window, coherent gain,
// 128 normalization, fftshift, linear power average and quantizer.
static_assert(spec_an::kMaxFft==max_fft,"pinned stock FFT extent");
struct Workspace {
    spec_an::dsp::CFloat work[max_fft];
    float power[max_fft];float weights[max_fft];
    float sin_q[max_fft/4+1];
    unsigned cached_n{0},cached_window{0},log2n{0};
    float scale{0};
    void prepare(unsigned n,unsigned w){
        if(cached_n==n&&cached_window==w)return;
        if(!cached_n)spec_an::dsp::init_sin_table(sin_q);
        log2n=8;while((1u<<log2n)<n)++log2n;
        const unsigned stride=2048u/n;
        for(unsigned i=0;i<n;++i)weights[i]=window_weight(w,i*stride);
        scale=1.0f/(float(n)*(w==0?1.0f:w==1?0.5f:0.21557895f));
        cached_n=n;cached_window=w;
    }
};
static_assert(sizeof(Workspace)==34836,"F7 bounded workspace");
template<class Sample>
__attribute__((noinline)) inline void load_weighted(Workspace& ws,unsigned first,unsigned n,Sample sample){
    // Read each IQ once, directly into the bit-reversed FFT workspace.
    // After return, the raw input buffer is no longer read by this block.
    for(unsigned i=0;i<n;++i){
        const auto v=sample(first+i);
        const float w=ws.weights[i];
        ws.work[spec_an::dsp::bit_reverse(i,ws.log2n)]={v.real()*w,v.imag()*w};
    }
}
__attribute__((noinline)) inline void fft_qualified(Workspace& ws){
    spec_an::dsp::fft(ws.work,ws.log2n,ws.sin_q);
}
struct NoPrefetch {bool operator()(unsigned)const{return true;}};
struct NoProgress {void operator()()const{}};
struct NoAfterLoad {bool operator()(bool)const{return true;}};
template<class Sample,class Native,class Recapture,class Before=NoPrefetch,class Progress=NoProgress,class AfterLoad=NoAfterLoad>
bool acquire(Workspace& ws,neptun_dsp::Block& legacy,neptun_dsp::Power& legacy_power,
             uint8_t (&out)[max_fft],const neptun_config_wire::Request& r,
             Sample sample,Native native,Recapture recapture,Before before={},Progress progress={},AfterLoad after_load={}){
    if(!neptun_config_wire::valid(r)||r.page)return false;
    const unsigned n=neptun_config_wire::size(r);
    const bool separate=n*r.blocks>2048u;
    const unsigned base=separate?2048u-n:2048u-n*r.blocks;
    if(n==256&&r.window<2){
        neptun_window::measure(legacy,legacy_power,r.blocks,r.window!=0,
            [&](unsigned j,unsigned i){return sample(base+j*256u+i);},
            [&](neptun_dsp::Block& b){progress();native(b);progress();});
        for(unsigned i=0;i<256;++i){if(!(i&31u))progress();out[i]=quantize_target(legacy_power[i]);}
        return true;
    }
    ws.prepare(n,r.window);
    // First block overwrites every accumulator; no separate zero-fill pass.
    const float scale=ws.scale;
    const float inv_blocks=1.0f/float(r.blocks); // valid AVG is a power of two
    const unsigned mask=n-1;
    for(unsigned j=0;j<r.blocks;++j){
        if(separate&&j&&!recapture())return false;
        if(!before(j))return false;
        const unsigned first=base+(separate?0u:j*n);
        load_weighted(ws,first,n,sample);
        if(!after_load(separate&&j+1<r.blocks))return false;
        progress();fft_qualified(ws);progress();
        // Fuse last power accumulation with quantization; preserve arithmetic
        // order (scale each component before squaring) and exact FFT shift.
        for(unsigned k=0;k<n;++k){
            if(!(k&63u))progress();
            const auto& v=ws.work[(k+n/2)&mask];
            const float re=v.re*scale,im=v.im*scale;
            const float p=re*re+im*im;
            const float sum=j?ws.power[k]+p:p;
            if(j+1==r.blocks)out[k]=quantize_target(sum*inv_blocks);
            else ws.power[k]=sum;
        }
    }
    return true;
}
}
