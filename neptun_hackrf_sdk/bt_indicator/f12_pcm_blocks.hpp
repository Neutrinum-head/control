// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
#include <stddef.h>
// Local PCM transport, independent of the RF source and DMA implementation.
// One serialized owner. Feed only already validated PCM with a contiguous
// sample index. The sink must own its output buffer for all 32 writes.
namespace neptun::f12::audio {
class PcmBlocks {
public:
    static constexpr unsigned block_frames=32, capacity=64;
    enum class State:uint8_t { Idle, Ready, Fault };
    enum class Read:uint8_t { Audio, Silence, Fault };
private:
    int16_t ring_[capacity]{};
    uint64_t next_=0;
    uint32_t generation_=0;
    unsigned head_=0, count_=0;
    State state_=State::Idle;
    bool have_index_=false, reanchor_=false;
    void discard(){head_=count_=0;reanchor_=true;}
    void clear(){discard();have_index_=false;next_=0;}
    bool reject(){clear();state_=State::Fault;return false;}
public:
    PcmBlocks()=default;
    PcmBlocks(const PcmBlocks&)=delete;
    PcmBlocks& operator=(const PcmBlocks&)=delete;
    State state()const{return state_;}
    unsigned pending()const{return count_;}
    bool open(uint32_t generation,bool owner_confirmed){
        if(state_!=State::Idle||!owner_confirmed||!generation||generation<=generation_)return reject();
        generation_=generation;clear();state_=State::Ready;return true;
    }
    // Explicit discontinuity drops all queued samples. No replay or interpolation.
    bool gap(uint32_t generation){
        if(state_!=State::Ready||generation!=generation_)return reject();
        discard();return true;
    }
    bool append(uint32_t generation,uint64_t first,const int16_t* pcm,unsigned n,bool valid){
        if(state_!=State::Ready||generation!=generation_||!valid||(!pcm&&n)||n>capacity||first>UINT64_MAX-n)return reject();
        if(!n)return true;
        if(have_index_&&first<next_)return reject();
        // A dropped, otherwise valid range is consumed from the input timeline.
        // A retry of that range is a replay, not a newly acquired block.
        if((have_index_&&!reanchor_&&first!=next_)||n>capacity-count_){
            next_=first+n;have_index_=true;discard();return false;
        }
        for(unsigned i=0;i<n;++i)ring_[(head_+count_+i)&(capacity-1u)]=pcm[i];
        count_+=n;next_=first+n;have_index_=true;reanchor_=false;return true;
    }
    // An underflow discards a partial block; silence is not measured data.
    // An invalid output lease is a sticky fault, and destination is untouched.
    Read read(uint32_t generation,int16_t* out,unsigned n,bool output_lease){
        if(!out||n!=block_frames||!output_lease||state_!=State::Ready||generation!=generation_){reject();return Read::Fault;}
        if(count_<block_frames){discard();for(unsigned i=0;i<block_frames;++i)out[i]=0;return Read::Silence;}
        for(unsigned i=0;i<block_frames;++i)out[i]=ring_[(head_+i)&(capacity-1u)];
        head_=(head_+block_frames)&(capacity-1u);count_-=block_frames;return Read::Audio;
    }
    bool close(uint32_t generation,bool source_retired,bool sink_released){
        if(state_!=State::Ready||generation!=generation_||!source_retired||!sink_released)return reject();
        clear();state_=State::Idle;return true;
    }
};
static_assert((PcmBlocks::capacity&(PcmBlocks::capacity-1u))==0,"ring geometry");
static_assert(sizeof(PcmBlocks)<=160,"bounded local PCM staging");
}
