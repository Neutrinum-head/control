// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "f12_time_scope.hpp"
// Pure laboratory-data integration reference. Serialized calls only.
// Does not own RF, DMA, IPC or the sample clock. Evidence must originate
// from the upstream owner; this type cannot establish peripheral quiescence.
namespace neptun::f12 {
struct BlockKey {
    uint32_t sequence=0;
    Context context{};
    uint64_t first=0;
    uint16_t count=0;
};
struct BlockEvidence {
    uint32_t sequence=0;
    uint32_t epoch=0;
    bool complete=false;
    bool immutable=false;
    bool valid=false;
    bool ownership_known=false;
};
struct Features {
    Snapshot scope{};
    Components components{};
    uint32_t sequence=0;
};
enum class FeatureState:uint8_t { Empty, Collecting, Available, Fault };
class FeatureTransaction {
    TimeScope time_{};
    Features latest_{};
    BlockKey key_{};
    uint64_t sum2_=0;
    uint32_t sum_=0;
    uint16_t used_=0;
    FeatureState state_=FeatureState::Empty;
    void discard(){time_.gap();if(state_!=FeatureState::Fault)state_=FeatureState::Empty;}
public:
    FeatureState state()const{return state_;}
    void gap(){discard();}
    void ownership_fault(){discard();state_=FeatureState::Fault;}
    // 'continuous' is an explicit upstream assertion of uninterrupted
    // sample clock AND filter history, never inferred from adjacent IDs.
    // A new epoch or missing sequence always breaks temporal history.
    bool begin(const BlockKey& k,bool continuous){
        if(state_==FeatureState::Fault)return false;
        if(state_==FeatureState::Collecting){discard();return false;}
        const bool adjacent=key_.sequence && key_.sequence!=UINT32_MAX && k.sequence==key_.sequence+1u;
        const bool same=key_.context.same(k.context);
        if(!k.sequence||k.sequence<=key_.sequence||!k.context.valid()||
           k.context.epoch<key_.context.epoch||
           (key_.sequence&&k.context.epoch==key_.context.epoch&&!same)||
           !k.count||k.count>max_block||k.first>UINT64_MAX-k.count){discard();return false;}
        if(state_!=FeatureState::Available||!continuous||!adjacent||!same||
           k.first!=key_.first+key_.count)time_.gap();
        key_=k;sum_=0;sum2_=0;used_=0;
        if(!time_.begin(k.context,k.first,k.count)){discard();return false;}
        state_=FeatureState::Collecting;return true;
    }
    // Already computed Q4 envelope: one sample visit for time and moments.
    // The eventual DSP adapter must replace, not duplicate, its old moments.
    bool push(uint16_t a){
        if(state_!=FeatureState::Collecting||!time_.push(a)){discard();return false;}
        ++used_;sum_+=a;sum2_+=uint64_t(a)*a;return true;
    }
    bool finish(const BlockEvidence& e){
        if(state_==FeatureState::Fault)return false;
        if(!e.ownership_known){ownership_fault();return false;}
        if(state_!=FeatureState::Collecting||e.sequence!=key_.sequence||e.epoch!=key_.context.epoch||
           !e.complete||!e.immutable||!e.valid||used_!=key_.count){discard();return false;}
        if(!project_moments(used_,sum_,sum2_,latest_.components)||!time_.finish(latest_.scope)){discard();return false;}
        latest_.sequence=key_.sequence;state_=FeatureState::Available;return true;
    }
    // Copy only on demand, without recomputation. Output unchanged on rejection.
    // Concurrent M0/M4 publication still requires the existing qualified IPC.
    bool read(uint32_t sequence,uint32_t epoch,Features& out)const{
        if(state_!=FeatureState::Available||sequence!=latest_.sequence||epoch!=latest_.scope.context.epoch)return false;
        out=latest_;return true;
    }
};
static_assert(uint64_t(max_block)*max_envelope<=UINT32_MAX,"sum bound");
static_assert(sizeof(FeatureTransaction)<=848,"host reference budget");
} // namespace neptun::f12
