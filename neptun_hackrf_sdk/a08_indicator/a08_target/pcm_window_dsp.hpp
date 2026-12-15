// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "simple_demod.hpp"
#include <cmath>
namespace neptun_indicator::pcm_window {
constexpr unsigned frames=240,chunk=4096,slots=4,max_chunks=49;
inline bool rate_valid(uint32_t rate){return rate==5000000||rate==10000000||rate==20000000;}
inline unsigned samples(uint32_t rate){return rate/100u;} // 10 ms
inline unsigned chunks(uint32_t rate){return (samples(rate)+chunk-1)/chunk;}
inline unsigned length(uint32_t rate,unsigned block){
    const unsigned left=samples(rate)-block*chunk;return left<chunk?left:chunk;
}
// Unique, noncyclic LLI addresses identify the currently written block.
// 'current==total' is allowed only after final terminal count. The active
// destination is never readable, even if its old content looked complete.
inline unsigned first_safe(unsigned current,unsigned total){
    return current>=slots?current-slots+(current!=total):0;
}
inline bool admitted(unsigned block,unsigned before,unsigned after,unsigned total){
    return block<before&&before<=after&&after<=total&&block>=first_safe(after,total);
}
struct IQ {int16_t i,q;};
struct Batch {int16_t pcm[21];unsigned first{},used{};};
// Audio-only window: a cheap rational boxcar to 384 kHz, then the same
// AM/FM discriminator at 24 kHz. This is monitor quality, not a calibrated
// band measurement. No duplicate processing of the indicator's IQ block.
class Decoder {
    simple_demod::WindowDemod demod_{};
    simple_demod::Mode mode_{simple_demod::Mode::Off};
    uint32_t rate_{},next_{},skip_{},phase_{},frame_{};
    int32_t sum_i_{},sum_q_{},shift_{};
    unsigned count_{};
    void gap(unsigned start){
        const unsigned k=rate_/1000u;
        frame_=(start*24u+k-1u)/k;
        skip_=(frame_*k+23u)/24u;
        phase_=(skip_*384u)%k;
        sum_i_=sum_q_=0;count_=0;next_=start;
        demod_.begin(mode_,384000u);
    }
public:
    bool begin(simple_demod::Mode mode,uint32_t rate,int32_t shift){
        mode_=simple_demod::Mode::Off;
        if(!rate_valid(rate)||(shift!=0&&shift!=256&&shift!=-256)||
           (mode!=simple_demod::Mode::AM&&mode!=simple_demod::Mode::FM))return false;
        mode_=mode;rate_=rate;shift_=shift;gap(0);return true;
    }
    // Work on a local copy of Decoder and Batch. The DMA owner commits
    // both only after the source block remains immutable through the read.
    template<class Reader>
    bool feed(unsigned start,unsigned n,Reader read,Batch& out){
        out.used=0;
        if(mode_==simple_demod::Mode::Off||!n||n>chunk||start>samples(rate_)||n>samples(rate_)-start||start<next_)return false;
        if(start!=next_)gap(start);
        out.first=frame_;
        const unsigned rate_k=rate_/1000u;
        for(unsigned j=0;j<n;++j){
            const unsigned pos=start+j;
            const auto v=read(j);
            if(v.i<=-128||v.i>=127||v.q<=-128||v.q>=127)return false;
            if(pos<skip_)continue;
            int32_t i=v.i,q=v.q;
            if(shift_){
                const unsigned ph=(shift_>0?pos:0u-pos)&7u;
                if(ph&1u){const int32_t x=(i+q)*181;q=(q-i)*181;i=x;}
                else{i*=256;q*=256;}
                if(ph&2u){const int32_t x=i;i=q;q=-x;}
                if(ph&4u){i=-i;q=-q;}
            }
            sum_i_+=i;sum_q_+=q;++count_;phase_+=384u;
            if(phase_<rate_k)continue;
            phase_-=rate_k;
            const float inv=1.0f/float(count_*(shift_?256u:1u));
            const float fi=float(sum_i_)*inv,fq=float(sum_q_)*inv,p=fi*fi+fq*fq;
            sum_i_=sum_q_=0;count_=0;
            const uint32_t env=mode_==simple_demod::Mode::AM?uint32_t(std::sqrt(p)*256.0f+0.5f):0u;
            int16_t y=0;bool ready=false;
            if(!demod_.push(fi,fq,p,env,y,ready))return false;
            if(ready){
                if(out.used>=21||frame_>=frames)return false;
                out.pcm[out.used++]=y;++frame_;
            }
        }
        next_=start+n;return true;
    }
};
static_assert(max_chunks==(200000u+chunk-1)/chunk,"finite descriptor capacity");
}
