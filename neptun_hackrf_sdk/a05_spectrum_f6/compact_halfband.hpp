// SPDX-License-Identifier: GPL-2.0-or-later
// Candidate compact implementation of pinned Mayhem's 63-tap Q16 half-band.
// Coefficients: dsp_fir_taps.hpp:taps_audio_spectrum_halfband, 834076356ef4.
// No heap, no frame-sized raw storage. Exact stock rounding and saturation.
#pragma once
#include <stdint.h>
namespace neptun_f11 {
struct IQ16 {
    int16_t i{},q{};
    constexpr int16_t real() const {return i;}
    constexpr int16_t imag() const {return q;}
};
struct Taps63 {
    static constexpr unsigned odd_count=32,ring=32,even_ring=16,center_delay=15;
    static constexpr int asym=-1;
    static constexpr int16_t pairs[16]={-15,37,-70,117,-184,274,-393,548,-751,1018,-1374,1872,-2622,3910,-6794,20812};
};
// New coefficient candidate for central-half spectrum use only; not a
// replacement for the general SDK channel filter. See short_filter_audit.py.
struct Taps19 {
    static constexpr unsigned odd_count=10,ring=16,even_ring=8,center_delay=4;
    static constexpr int asym=3;
    static constexpr int16_t pairs[5]={71,-466,1717,-5109,20170};
};
template<class Taps> struct CompactStage {
    // Each output is at an odd input index. Even-numbered taps see the
    // previous odd-sample history; center uses the policy-specific even delay.
    IQ16 odd[2*Taps::ring]{},even[Taps::even_ring]{};
    unsigned pos{};
    bool pending{};
    static constexpr int16_t quantize(int64_t x){
        const auto r=(x+(x>=0?32768:-32768))/65536;
        return r>32767?32767:r< -32768?-32768:int16_t(r);
    }
    void reset(){for(auto& v:odd)v={};for(auto& v:even)v={};pos=0;pending=false;}
    bool push(IQ16 x,IQ16& out){
        if(!pending){even[pos&(Taps::even_ring-1u)]=x;pending=true;return false;}
        odd[pos]=odd[pos+Taps::ring]=x;
        const auto* p=odd+((pos+Taps::ring-(Taps::odd_count-1u))&(Taps::ring-1u));
        const auto c=even[(pos+Taps::even_ring-Taps::center_delay)&(Taps::even_ring-1u)];
        int64_t a=int32_t(c.i)*32767+Taps::asym*int32_t(x.i);
        int64_t b=int32_t(c.q)*32767+Taps::asym*int32_t(x.q);
        for(unsigned k=0;k<Taps::odd_count/2;++k){
            a+=int32_t(p[k].i+p[Taps::odd_count-1-k].i)*Taps::pairs[k];
            b+=int32_t(p[k].q+p[Taps::odd_count-1-k].q)*Taps::pairs[k];
        }
        out={quantize(a),quantize(b)};
        pos=(pos+1)&(Taps::ring-1u);pending=false;return true;
    }
};
// Collector-compatible streaming backend. Only final stage outputs are
// stored; intermediate outputs remain scalars. Same x128 input normalization.
template<class Stage> class CompactBackend {
    Stage stages_[9]{};
    IQ16 output_[256]{};
    unsigned shift_{};
public:
    struct Out{const IQ16* p;unsigned count;};
    bool reset(unsigned s){if(!s||s>9)return false;shift_=s;for(unsigned i=0;i<s;++i)stages_[i].reset();return true;}
    template<class Raw> Out process(const Raw* raw,unsigned n,unsigned s){
        if(!raw||n!=512||!s||s!=shift_)return {nullptr,0};
        unsigned count=0;
        for(unsigned k=0;k<n;++k){
            IQ16 v{int16_t(int(raw[k].real())*128),int16_t(int(raw[k].imag())*128)};
            unsigned j=0;
            for(;j<s;++j)if(!stages_[j].push(v,v))break;
            if(j==s)output_[count++]=v;
        }
        return {output_,count};
    }
};
using CompactHalfband=CompactStage<Taps63>;
using ShortHalfband=CompactStage<Taps19>;
using CompactHalfbandBackend=CompactBackend<CompactHalfband>;
using ShortHalfbandBackend=CompactBackend<ShortHalfband>;
}
