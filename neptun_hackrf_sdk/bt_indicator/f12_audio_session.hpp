// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "f12_host/f12_audio_causal.hpp"
#include "f12_pcm_blocks.hpp"
// Generic serialized audio session for validated laboratory envelope samples.
// No hardware ownership, DMA control or radio scheduling is inferred here.
// Source sequence/epoch remain monotonic across open/close of this object.
namespace neptun::f12::audio {
class Session {
public:
    enum class State:uint8_t { Idle, Ready, Collecting, Fault };
private:
    CausalPcm filter_{};
    PcmBlocks queue_{};
    BlockKey key_{};
    uint64_t next_pcm_=0;
    uint32_t generation_=0;
    State state_=State::Idle;
    bool previous_=false;
    bool fault(){filter_.gap();previous_=false;state_=State::Fault;return false;}
    bool discontinuity(){
        filter_.gap();previous_=false;
        if(!queue_.gap(generation_))return fault();
        state_=State::Ready;return true;
    }
public:
    Session()=default;
    Session(const Session&)=delete;
    Session& operator=(const Session&)=delete;
    State state()const{return state_;}
    unsigned pending()const{return state_==State::Fault?0:queue_.pending();}
    bool open(uint32_t generation,bool source_owned,bool sink_owned){
        if(state_!=State::Idle||!source_owned||!sink_owned||!queue_.open(generation,true))return fault();
        generation_=generation;next_pcm_=0;previous_=false;state_=State::Ready;return true;
    }
    // Caller supplies actual source continuity, including sample clock/filter history.
    bool begin(const BlockKey& key,bool continuous,bool source_owned){
        if(state_!=State::Ready||!source_owned)return fault();
        const bool adjacent=previous_&&key_.sequence!=UINT32_MAX&&key.sequence==key_.sequence+1u&&
            key_.context.same(key.context)&&key.first==key_.first+key_.count;
        const bool join=continuous&&adjacent;
        if(!join&&!discontinuity())return false;
        if(!filter_.begin(key,join))return fault();
        key_=key;state_=State::Collecting;return true;
    }
    bool push(uint16_t envelope){
        if(state_!=State::Collecting)return fault();
        if(!filter_.push(envelope)){discontinuity();return false;}
        return true;
    }
    bool finish(const BlockEvidence& evidence){
        if(state_!=State::Collecting||!evidence.ownership_known)return fault();
        if(!filter_.finish(evidence)){discontinuity();return false;}
        unsigned n=0;const auto* pcm=filter_.read(key_.sequence,key_.context.epoch,n);
        if(!pcm||next_pcm_>UINT64_MAX-n)return fault();
        const auto first=next_pcm_;next_pcm_+=n;
        if(!queue_.append(generation_,first,pcm,n,true)){
            if(queue_.state()==PcmBlocks::State::Fault)return fault();
            discontinuity();return false;
        }
        previous_=true;state_=State::Ready;return true;
    }
    bool gap(bool source_owned){
        if((state_!=State::Ready&&state_!=State::Collecting)||!source_owned)return fault();
        return discontinuity();
    }
    PcmBlocks::Read take(int16_t* dst,unsigned count,bool sink_lease){
        if(state_!=State::Ready||!sink_lease){fault();return PcmBlocks::Read::Fault;}
        auto r=queue_.read(generation_,dst,count,sink_lease);
        if(r==PcmBlocks::Read::Fault)fault();
        return r;
    }
    // The actual source and sink owners must independently confirm retirement.
    bool close(bool source_retired,bool sink_released){
        if(state_!=State::Ready||!source_retired||!sink_released||
           !queue_.close(generation_,source_retired,sink_released))return fault();
        filter_.gap();previous_=false;state_=State::Idle;return true;
    }
};
static_assert(sizeof(Session)<=560,"bounded serialized audio session");
}
