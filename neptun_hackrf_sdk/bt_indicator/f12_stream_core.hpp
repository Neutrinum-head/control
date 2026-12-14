// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "f12_audio_session.hpp"
#include <math.h>
// Laboratory aggregate-energy stream. No protocol payload, recording or identity.
// Input must be an immutable block whose clock continuity was proven upstream.
namespace neptun::f12::stream {
constexpr unsigned slots=4, raw_count=3072, chunk_count=1536;
static_assert(raw_count==2*chunk_count&&chunk_count<=max_block,"stream geometry");
struct Iq {int8_t i,q;};
// Exact rounded Q4 magnitude on the entire C8 power domain. FP32 square root
// is only an initial estimate; integer correction enforces the rounding rule.
inline uint16_t envelope(uint32_t power){
    const uint32_t n=power<<8;
    const float x=float(n);
    float y;
#if defined(__ARM_FP) && (__ARM_FP & 4)
    asm("vsqrt.f32 %0, %1" : "=t"(y) : "t"(x));
#else
    y=sqrtf(x);
#endif
    uint32_t r=uint32_t(y);
    if(r*r>n)--r;
    if((r+1)*(r+1)<=n)++r;
    return uint16_t(r+(n-r*r>r));
}
inline void bump(uint32_t& v){if(v!=UINT32_MAX)++v;}
// IRQ index is the NEXT linked descriptor. A single expected transition is
// not enough: the elapsed-tick bound rules out a complete unobserved wrap.
// For 4x3072 at nominal 4 MS/s, full ring time is 3.072 ms. At 1 kHz ticks
// a difference <=1 implies less than 2 ms elapsed. Rate is a hardware premise.
struct Observation {uint32_t serial=0,gap=0,tick=0;unsigned next=1;bool fault=false;};
class Cursor {
    Observation o_{},older_{};
public:
    void start(uint32_t tick){o_={0,0,tick,1,false};older_={};}
    void fail(){o_.fault=true;}
    void irq(unsigned next,uint32_t tick){
        if(o_.fault)return;
        if(next>=slots||o_.serial==UINT32_MAX){fail();return;}
        older_=o_;
        if(next!=((o_.next+1u)&3u)||uint32_t(tick-o_.tick)>1u){
            if(o_.gap==UINT32_MAX){fail();return;}
            ++o_.gap;
        }
        ++o_.serial;o_.next=next;o_.tick=tick;
    }
    Observation read()const{return o_;}
    Observation older()const{return older_;}
};
inline bool copy_admitted(Observation a,Observation b,unsigned before,unsigned after,uint32_t elapsed,bool hardware_quiet_error_free){
    return hardware_quiet_error_free&&!a.fault&&!b.fault&&a.serial&&
        a.serial==b.serial&&a.gap==b.gap&&a.next==b.next&&a.next==before&&before==after&&elapsed<=1u;
}
inline bool adjacent(Observation previous,Observation next){
    return previous.serial&&previous.serial!=UINT32_MAX&&!previous.fault&&!next.fault&&
        next.serial==previous.serial+1u&&next.gap==previous.gap;
}
// Only the two most recent, proven adjacent DMA completions are eligible.
// The older slot is two positions from the active slot in the four-slot ring.
// Native copy must STILL pass the unchanged latest-cursor stability proof.
inline Observation pending(Observation latest,Observation older,uint32_t consumed){
    if(adjacent(older,latest)&&older.next<slots&&latest.next<slots&&
       latest.next==((older.next+1u)&3u)&&uint32_t(latest.tick-older.tick)<=1u&&
       older.serial>consumed)return older;
    return latest;
}
// One shared Q4 envelope visit supplies both audio and requested display
// snapshot. A snapshot may be decimated in time; PCM is never synthesized
// from omitted source data. Raw FPGA-band energy, not the old finite FIR.
class Core {
    audio::Session pcm_{};
    FeatureTransaction feature_{};
    Features latest_{};
    uint32_t generation_=0,epoch_=0,sequence_=0;
    uint64_t first_=0;
    bool running_=false,previous_=false,valid_=false,want_=true,fault_=false;
    uint32_t gaps_=0,clips_=0,blocks_=0;
    uint16_t peak_=0;
    bool fail(){valid_=false;fault_=true;return false;}
public:
    bool start(uint32_t generation,bool rx_owned,bool audio_owned){
        if(running_||fault_||epoch_==UINT32_MAX||!pcm_.open(generation,rx_owned,audio_owned))return fail();
        generation_=generation;++epoch_;first_=0;previous_=valid_=false;want_=running_=true;
        gaps_=clips_=blocks_=0;peak_=0;feature_.gap();return true;
    }
    bool gap(){
        valid_=previous_=false;want_=true;first_=0;feature_.gap();
        if(!running_||fault_||epoch_==UINT32_MAX||!pcm_.gap(true))return fail();
        ++epoch_;bump(gaps_);return true;
    }
    enum class Result:uint8_t {Valid,Gap,Fault};
    template<class Sample> Result process(unsigned count,bool contiguous,bool immutable,Sample sample){
        if(!running_||fault_||!immutable||!count||count>max_block||sequence_==UINT32_MAX){fail();return Result::Fault;}
        if(previous_&&!contiguous&&!gap())return Result::Fault;
        if(first_>UINT64_MAX-count){fail();return Result::Fault;}
        const BlockKey k{++sequence_,{epoch_,4000000u,0,max_envelope,0},first_,uint16_t(count)};
        const bool view=want_;
        if(!pcm_.begin(k,previous_&&contiguous,true)||(view&&!feature_.begin(k,false))){fail();return Result::Fault;}
        uint32_t power_sum=0;unsigned power_n=0;uint16_t peak=0;
        bool clip=false,ok=true;
        for(unsigned i=0;i<count;++i){
            const Iq x=sample(i);
            if(x.i==-128||x.i==127||x.q==-128||x.q==127){clip=true;break;}
            const uint32_t p=uint32_t(int32_t(x.i)*x.i+int32_t(x.q)*x.q);
            const auto a=envelope(p);
            if(!pcm_.push(a)||(view&&!feature_.push(a))){ok=false;break;}
            if(view){power_sum+=p;if(++power_n==16){const auto mean=uint16_t((power_sum+8u)/16u);if(mean>peak)peak=mean;power_sum=0;power_n=0;}}
        }
        if(clip||!ok){if(clip)bump(clips_);return gap()?Result::Gap:Result::Fault;}
        const BlockEvidence e{k.sequence,k.context.epoch,true,true,true,true};
        if(!pcm_.finish(e))return pcm_.state()==audio::Session::State::Fault?(fail(),Result::Fault):(gap()?Result::Gap:Result::Fault);
        if(view){
            if(!feature_.finish(e)||!feature_.read(k.sequence,k.context.epoch,latest_)){fail();return Result::Fault;}
            valid_=true;want_=false;peak_=peak;
        }
        first_+=count;previous_=true;bump(blocks_);return Result::Valid;
    }
    void request_snapshot(){want_=true;}
    const Features* latest()const{return running_&&!fault_&&valid_?&latest_:nullptr;}
    uint32_t gaps()const{return gaps_;} uint32_t clips()const{return clips_;} uint32_t blocks()const{return blocks_;}
    uint16_t peak()const{return peak_;}
    audio::Session& pcm(){return pcm_;}
    bool stop(bool rx_retired,bool audio_retired){
        valid_=false;
        if(!running_||fault_||!pcm_.close(rx_retired,audio_retired))return fail();
        running_=previous_=false;feature_.gap();return true;
    }
};
static_assert(sizeof(Core)<2048,"bounded integration state");
}
