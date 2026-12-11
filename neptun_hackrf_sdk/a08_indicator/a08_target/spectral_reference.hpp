// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Reuse the existing SPECTRUM Hann/linear-power path with caller-owned
// scratch space. No radio ownership, retune, extra capture or FFT copy.
#include "../../a04_f6/windowed_spectrum.hpp"
#include "rf_observation.hpp"
#include "compact_math.hpp"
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
// Spectral-only candidate: quantize to the existing 0.1 dB cell format.
// Guard the range endpoints and half-integer rounding boundaries with
// the binary64 reference. The 0.002 db10 guard is subject to numerical
// qualification; this function is not yet called by physical RX.
inline bool convert_power(float p,int16_t& out){
    if(!(p>0)||!std::isfinite(p))return false;
    float db;
    if(compact_math::fp32::power_db10(p,db)){
        constexpr float guard=0.002f;
        if(db<-2000.0f-guard||db>100.0f+guard)return false;
        const int q=int(db+(db>=0?0.5f:-0.5f));
        const float distance=std::abs(db-float(q));
        if(db>-2000.0f+guard&&db<100.0f-guard&&distance<0.5f-guard){
            out=int16_t(q);return true;
        }
    }
    const double exact=100*compact_math::log10(double(p));
    if(exact<-2000||exact>100)return false;
    out=int16_t(exact+(exact>=0?0.5:-0.5));return true;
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
// Compact selected-bin implementation for the protected native image.
// Same Hann, FFT256 and eight contiguous windows as the reference. The
// DIF transform leaves bit-reversed output; only selected cells are read.
// One float recurrence per window sample and per stage twiddle, never
// one transcendental evaluation per sample/butterfly. No full power array.
struct CompactScratch {
    struct IQ {float i,q;};
    IQ work[256];
    float power[2][an::cells];
};
static_assert(sizeof(CompactScratch)==2112,"selected spectral scratch");
inline void rotate(float& c,float& s,float a,float b){
    const float next=c*a-s*b;s=s*a+c*b;c=next;
}
constexpr float root_c=0.9996988186962042f,root_s=-0.0245412285229123f;
#if defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline void compact_transform(CompactScratch& scratch){
    float a=root_c,b=root_s;
    for(unsigned span=256;span>=2;span>>=1){
        const unsigned half=span>>1;
        float c=1,s=0;
        for(unsigned j=0;j<half;++j){
            for(unsigned k=j;k<256;k+=span){
                auto& x=scratch.work[k];auto& y=scratch.work[k+half];
                const float i=x.i-y.i,q=x.q-y.q;
                x.i+=y.i;x.q+=y.q;
                y={i*c-q*s,q*c+i*s};
            }
            rotate(c,s,a,b);
        }
        rotate(a,b,a,b);
    }
}
template<class Reader>
void compact_power(CompactScratch& scratch,const Selection& selection,Reader read){
    for(auto& side:scratch.power)for(auto& p:side)p=0;
    // Input is normalized to ADC full scale, as in measure().
    for(unsigned window=0;window<8;++window){
        float c=1,s=0;
        for(unsigned j=0;j<256;++j){
            const auto x=read(window*256+j);
            const float w=1-c;
            scratch.work[j]={x.real()*w,x.imag()*w};
            rotate(c,s,root_c,root_s);
        }
        compact_transform(scratch);
        for(unsigned side=0;side<2;++side){
            const auto* bins=side?selection.right:selection.left;
            const unsigned mask=side?selection.rm:selection.lm;
            for(unsigned j=0;j<an::cells;++j)if(mask&(1u<<j)){
                const auto& x=scratch.work[neptun_dsp::reverse8((bins[j]+128u)&255u)];
                scratch.power[side][j]+=x.i*x.i+x.q*x.q;
            }
        }
    }
    // 1/(8*256^2), the same normalized average as the old full FFT.
    for(auto& side:scratch.power)for(auto& p:side)p*=0x1p-19f;
}
template<class Reader,class Convert>
an::Estimate compact_measure(CompactScratch& scratch,const Selection& selection,
                    uint32_t rate,bool qualified,Reader read,Convert convert){
    if(!qualified||!rate)return {an::Status::Invalid,an::unavailable};
    compact_power(scratch,selection,read);
    int16_t db[2][an::cells]{};
    uint8_t mask[2]={selection.lm,selection.rm};
    const float inv_enbw=256.0f/(1.5f*float(rate));
    for(unsigned side=0;side<2;++side)for(unsigned j=0;j<an::cells;++j){
        if((mask[side]&(1u<<j))&&!convert(scratch.power[side][j]*inv_enbw,db[side][j]))
            mask[side]&=uint8_t(~(1u<<j));
    }
    return an::estimate(db[0],mask[0],db[1],mask[1],true);
}
// Compact native converter reuses the already-linked exact scalar log.
// Keep the independent FP32 candidate and its strict regression suite.
inline bool compact_convert_reference(float p,int16_t& out){
    if(!(p>0)||!std::isfinite(p))return false;
    const double exact=100*compact_math::log10(double(p));
    if(exact<-2000||exact>100)return false;
    out=int16_t(exact+(exact>=0?0.5:-0.5));return true;
}
// Research-only RAM/code tradeoff: build the 2100 exact quantizer
// transitions in caller-owned storage. Native does NOT allocate this table;
// only the HOST research test instantiates it until RAM and speed qualify.
struct SpectralThresholds {
    static constexpr unsigned count=2100;
    uint32_t edge[count];
    static uint64_t high_product(uint64_t a,uint64_t b){
        const uint32_t al=uint32_t(a),ah=uint32_t(a>>32),bl=uint32_t(b),bh=uint32_t(b>>32);
        const uint64_t p=uint64_t(al)*bl;
        const uint64_t q=uint64_t(ah)*bl+(p>>32);
        const uint64_t r=uint64_t(al)*bh+uint32_t(q);
        return uint64_t(ah)*bh+(q>>32)+(r>>32);
    }
    void prepare(){
        uint64_t m=0x5f8a7d8bf6c0ede6ULL; // normalized Q62 10^(-1999.5/100)
        constexpr uint64_t d=0x05f687901262c24eULL; // Q64 (10^(1/100)-1)
        uint32_t exponent=60;
        for(unsigned i=0;i<count;++i){
            edge[i]=(exponent<<23)+uint32_t((m+((uint64_t(1)<<39)-1))>>39)-(1u<<23);
            m+=high_product(m,d);
            if(m>>63){m>>=1;++exponent;}
        }
    }
    bool convert(float p,int16_t& out)const{
        const uint32_t u=compact_math::fp32::bits(p);
        if(u<0x1e3ce509u||u>0x41200000u)return false;
        unsigned lo=0,hi=count;
        while(lo<hi){const unsigned mid=(lo+hi)>>1;if(u>=edge[mid])lo=mid+1;else hi=mid;}
        out=int16_t(int(lo)-2000);return true;
    }
};
static_assert(sizeof(SpectralThresholds)==8400,"research threshold footprint");
inline bool compact_convert(float p,int16_t& out){
#if defined(NEPTUN_A09_LINEAR_ACT)
    // The exact accepted positive binary32 domain is [ceil_f(1e-20),10].
    // Both endpoint neighborhoods and every half-cell transition are
    // compared to the original converter and libm in the unchanged suite.
    const uint32_t u=compact_math::fp32::bits(p);
    if(u<0x1e3ce509u||u>0x41200000u)return false;
    out=int16_t(compact_math::round_small(100*compact_math::log10(double(p))));
    return true;
#elif defined(NEPTUN_A09_ADAPTIVE)
    return convert_power(p,out);
#else
    return compact_convert_reference(p,out);
#endif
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
