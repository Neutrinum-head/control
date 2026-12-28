// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "measurement_core.hpp"
#include "windowed_spectrum_f6.hpp"
#include "spec_an_dsp.hpp" // pinned Mayhem, no new library
#include <new>
#include <type_traits>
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
// IEEE binary32 exponent buckets restrict the exact threshold search.
// Original edge guard and saturation remain unchanged.
static constexpr uint8_t exponent_bounds[27][2]={
    {0,2},{2,5},{5,8},{8,11},{11,14},{14,17},{17,20},{20,23},{23,26},
    {26,29},{29,32},{32,35},{35,38},{38,41},{41,44},{44,47},{47,50},{50,53},
    {53,56},{56,59},{59,62},{62,65},{65,68},{68,71},{71,74},{74,77},{77,80}
};
static_assert(sizeof(float)==4,"binary32 target");
// CI82 Cortex-M4F/newlib GCC9.2.1 exact first binary32 input for each
// integer decision. Derived from the positive-normal path of the linked
// IEEE log10/logf and fused final 80+10*log10 operation. HOST keeps the
// original libc oracle, since HOST and ARM rounding differ at boundaries.
// CI82 log routines machine-byte SHA256:
// 90ffd5c30f8fce65d4a5590248e347b9319c19e59cfcde06231016c8e4bff574
static constexpr uint32_t exact_threshold_bits[80]={
0x3240c2e4u, 0x3272ac0au, 0x3298c0c2u, 0x32c04e04u, 0x32f218e8u, 0x33186424u, 0x333fd95eu, 0x3371860du,
0x339807bfu, 0x33bf650cu, 0x33f0f39du, 0x3417ab87u, 0x343ef0f3u, 0x34706185u, 0x34974f91u, 0x34be7d2du,
0x34efcfb5u, 0x3516f3c8u, 0x353e09a1u, 0x356f3e4fu, 0x35969842u, 0x35bd9668u, 0x35eead2fu, 0x36163ce9u,
0x363d2375u, 0x366e1c79u, 0x3695e1d2u, 0x36bcb0bau, 0x36ed8c09u, 0x371586f2u, 0x373c3e53u, 0x376cfc02u,
0x37952c3eu, 0x37bbcc23u, 0x37ec6c41u, 0x3814d1ccu, 0x383b5a46u, 0x386bdce9u, 0x38947786u, 0x38bae8a0u,
0x38eb4de3u, 0x39141d7fu, 0x393a7750u, 0x396abf2fu, 0x3993c3abu, 0x39ba063bu, 0x39ea30d3u, 0x3a136a14u,
0x3a39956au, 0x3a69a2ccu, 0x3a9310aeu, 0x3ab924dfu, 0x3ae91524u, 0x3b12b77eu, 0x3b38b496u, 0x3b6887cau,
0x3b925e84u, 0x3bb84499u, 0x3be7fac5u, 0x3c1205c0u, 0x3c37d4d8u, 0x3c676e18u, 0x3c91ad36u, 0x3cb7655fu,
0x3ce6e1bau, 0x3d1154dau, 0x3d36f620u, 0x3d6655b5u, 0x3d90fcb7u, 0x3db6872eu, 0x3de5ca08u, 0x3e10a4cau,
0x3e36187du, 0x3e653eafu, 0x3e904d14u, 0x3eb5aa10u, 0x3ee4b3a9u, 0x3f0ff592u, 0x3f353be6u, 0x3f6428f9u,
};
__attribute__((noinline,noclone)) inline uint8_t quantize_exact_target(float p){
    if(!(p>1e-8f))return 0;
    if(p>=1.f)return 80;
    uint32_t b;std::memcpy(&b,&p,4);
    // Positive binary32 values are unsigned-order preserving. Each exponent
    // contains at most three boundaries. Same buckets as the original LUT.
    const unsigned e=(b>>23)-100u;
    unsigned lo=e?3u*e-1u:0u,hi=3u*e+2u;
    while(lo<hi){const unsigned mid=(lo+hi)>>1;if(b<exact_threshold_bits[mid])hi=mid;else lo=mid+1;}
    return uint8_t(lo);
}
#if defined(BASEBAND_neptun_memory)
#if !defined(__ARM_PCS_VFP) || !defined(__NEWLIB__)
#error F17.3 requires pinned hard-float newlib baseline
#endif
inline uint8_t quantize_target(float p){return quantize_exact_target(p);}
#else
inline uint8_t quantize_target(float p){
    if(!(p>1e-8f))return 0;
    if(p>=1.0f)return 80;
    uint32_t bits;std::memcpy(&bits,&p,sizeof(bits));
    const unsigned e=(bits>>23)&255u;
    unsigned lo=0,hi=80;
    if(e>=100u&&e<=126u){lo=exponent_bounds[e-100u][0];hi=exponent_bounds[e-100u][1];}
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
#endif
// Reuse Mayhem's actual FFT (radix-4 first pass, quarter-wave table,
// direct float butterflies). Keep NEPTUN time-domain window, coherent gain,
// 128 normalization, fftshift, linear power average and quantizer.
static_assert(spec_an::kMaxFft==max_fft,"pinned stock FFT extent");
struct Workspace {
    struct General {spec_an::dsp::CFloat work[max_fft];float power[max_fft];};
    struct Legacy {neptun_dsp::Block work;neptun_dsp::Power power;};
    static_assert(std::is_trivially_destructible<General>::value&&std::is_trivially_destructible<Legacy>::value,"workspace lifetime");
    union Storage {
        General general;
        Legacy legacy;
        constexpr Storage():general{}{}
    } storage{};
    float weights[max_fft];
    float sin_q[max_fft/4+1];
    unsigned cached_n{0},cached_window{0},log2n{0};
    float scale{0};
    bool legacy_active{false};
    Legacy& prepare_legacy(){
        if(!legacy_active){::new(static_cast<void*>(&storage.legacy)) Legacy;legacy_active=true;}
        return storage.legacy;
    }
    void prepare(unsigned n,unsigned w){
        if(legacy_active){::new(static_cast<void*>(&storage.general)) General;legacy_active=false;}
        if(cached_n==n&&cached_window==w)return;
        if(!cached_n)spec_an::dsp::init_sin_table(sin_q);
        log2n=8;while((1u<<log2n)<n)++log2n;
        const unsigned stride=2048u/n;
        for(unsigned i=0;i<n;++i)weights[i]=window_weight(w,i*stride);
        scale=1.0f/(float(n)*(w==0?1.0f:w==1?0.5f:0.21557895f));
        cached_n=n;cached_window=w;
    }
};
static_assert(sizeof(Workspace)<=34840,"F13 bounded shared workspace");
static_assert(sizeof(Workspace::Legacy)==3072,"legacy workspace extent");
template<class Sample>
__attribute__((noinline)) inline void load_weighted(Workspace& ws,unsigned first,unsigned n,Sample sample){
    // Read each IQ once, directly into the bit-reversed FFT workspace.
    // After return, the raw input buffer is no longer read by this block.
    for(unsigned i=0;i<n;++i){
        const auto v=sample(first+i);
        const float w=ws.weights[i];
        ws.storage.general.work[spec_an::dsp::bit_reverse(i,ws.log2n)]={v.real()*w,v.imag()*w};
    }
}
// Pair adjacent stock DIT stages, retaining intermediate complex
// values in registers. First pass is the pinned stock radix-4 kernel.
using FftValue=spec_an::dsp::CFloat;
inline FftValue fft_rot(FftValue v,float c,float s){
    return {c*v.re+s*v.im,c*v.im-s*v.re};
}
inline FftValue fft_add(FftValue a,FftValue b){return {a.re+b.re,a.im+b.im};}
inline FftValue fft_sub(FftValue a,FftValue b){return {a.re-b.re,a.im-b.im};}
__attribute__((noinline)) inline void fft_qualified(Workspace& ws){
    auto* const x=ws.storage.general.work;const auto* const tab=ws.sin_q;
    const unsigned n=1u<<ws.log2n;
    for(unsigned i=0;i<n;i+=4)spec_an::dsp::fft(x+i,2,tab);
    unsigned m=4;
    for(;2*m<n;m*=4){
        const unsigned stride=max_fft/(4*m);
        for(unsigned k=0;k<m;++k){
            const unsigned a=k*stride,b=2*a;
            const float c=tab[512-a],s=tab[a];
            const float c0=b<=512?tab[512-b]:-tab[b-512];
            const float s0=b<=512?tab[b]:tab[1024-b];
            for(unsigned i=k;i<n;i+=4*m){
                const auto u=x[i],v=fft_rot(x[i+m],c0,s0);
                const auto z=x[i+2*m],t=fft_rot(x[i+3*m],c0,s0);
                const auto p=fft_add(u,v),q=fft_sub(u,v);
                const auto rr=fft_rot(fft_add(z,t),c,s);
                const auto ss=fft_rot(fft_sub(z,t),-s,c);
                x[i]=fft_add(p,rr);x[i+2*m]=fft_sub(p,rr);
                x[i+m]=fft_add(q,ss);x[i+3*m]=fft_sub(q,ss);
            }
        }
    }
    if(m<n){
        const unsigned stride=max_fft/(2*m);
        for(unsigned k=0;k<m;++k){
            const unsigned a=k*stride;
            const float c=a<=512?tab[512-a]:-tab[a-512];
            const float s=a<=512?tab[a]:tab[1024-a];
            const auto u=x[k],v=fft_rot(x[k+m],c,s);
            x[k]=fft_add(u,v);x[k+m]=fft_sub(u,v);
        }
    }
}
inline void power_bin(float* power,uint8_t* out,unsigned k,unsigned j,unsigned blocks,float inv_blocks,float re,float im){
    const float p=re*re+im*im;
    const float sum=j?power[k]+p:p;
    if(j+1==blocks)out[k]=quantize_target(sum*inv_blocks);
    else power[k]=sum;
}
struct NoPrefetch {bool operator()(unsigned)const{return true;}};
struct NoProgress {void operator()()const{}};
struct NoAfterLoad {bool operator()(bool)const{return true;}};
struct NoFinalLoad {bool operator()()const{return true;}};
template<class Sample,class Native,class Recapture,class Before=NoPrefetch,class Progress=NoProgress,class AfterLoad=NoAfterLoad,class FinalLoad=NoFinalLoad>
bool acquire(Workspace& ws,uint8_t (&out)[max_fft],const neptun_config_wire::Request& r,
             Sample sample,Native native,Recapture recapture,Before before={},Progress progress={},AfterLoad after_load={},FinalLoad final_load={}){
    if(!neptun_config_wire::valid(r)||r.page)return false;
    const unsigned n=neptun_config_wire::size(r);
    const bool separate=n*r.blocks>2048u;
    const unsigned base=separate?2048u-n:2048u-n*r.blocks;
    if(n==256&&r.window<2){
        auto& legacy=ws.prepare_legacy();
        const float inv_blocks=1.0f/float(r.blocks);
        for(unsigned j=0;j<r.blocks;++j){
            if(!before(j))return false;
            for(unsigned i=0;i<256;++i){
                const auto v=sample(base+j*256u+i);
                legacy.work[spec_an::dsp::bit_reverse(i,8)]=r.window?v*neptun_window::coefficient(i):v;
            }
            if(!after_load(false))return false;
            // No further IQ reads after the final load. Keep owner quiet proof.
            if(j+1==r.blocks&&!final_load())return false;
            progress();native(legacy.work);progress();
            for(unsigned k=0;k<256;++k){
                if(!(k&31u))progress();
                const auto& v=legacy.work[(k+128u)&255u];
                power_bin(legacy.power.data(),out,k,j,r.blocks,inv_blocks,v.real()*(1.0f/256.0f),v.imag()*(1.0f/256.0f));
            }
        }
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
        if(j+1==r.blocks&&!final_load())return false;
        progress();fft_qualified(ws);progress();
        // Fuse last power accumulation with quantization; preserve arithmetic
        // order (scale each component before squaring) and exact FFT shift.
        for(unsigned k=0;k<n;++k){
            if(!(k&63u))progress();
            const auto& v=ws.storage.general.work[(k+n/2)&mask];
            const float re=v.re*scale,im=v.im*scale;
            power_bin(ws.storage.general.power,out,k,j,r.blocks,inv_blocks,re,im);
        }
    }
    return true;
}
}
