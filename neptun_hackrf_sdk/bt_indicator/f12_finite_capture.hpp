// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "f12_feature_transaction.hpp"
// Reference adapter for retired finite laboratory captures. No RF control,
// DMA control or inter-core publication. The caller owns the actual proof.
namespace neptun::f12 {
struct WindowMoments { uint32_t count=0, sum=0, sum2=0; };
class FiniteCapture {
    TimeScope scope_{};
    BlockKey key_{};
    uint64_t sum2_=0;
    uint32_t sum_=0;
    unsigned count_=0, used_=0;
    FeatureState state_=FeatureState::Empty;
    Features result_{};
    void reject(){scope_.gap();if(state_!=FeatureState::Fault)state_=FeatureState::Empty;}
public:
    FeatureState state() const {return state_;}
    // Independent finite DMA capture and FIR warm-up: ALWAYS a gap.
    bool begin(const BlockKey& k){
        if(state_==FeatureState::Fault)return false;
        if(state_==FeatureState::Collecting||!k.sequence||k.sequence<=key_.sequence||
           !k.context.valid()||k.context.epoch<key_.context.epoch||
           (key_.sequence&&k.context.epoch==key_.context.epoch&&!k.context.same(key_.context))||
           !k.count||k.count>max_block||k.first>UINT64_MAX-k.count){reject();return false;}
        key_=k;scope_.gap();count_=used_=sum_=0;sum2_=0;
        if(!scope_.begin(k.context,k.first,k.count)){reject();return false;}
        state_=FeatureState::Collecting;return true;
    }
    // No new moments or sqrt here. Consume the exact existing Q4 envelope.
    bool sample(uint16_t a){
        if(state_!=FeatureState::Collecting||!scope_.push(a)){reject();return false;}
        ++used_;return true;
    }
    // Reuse already accumulated disjoint ACT-window moments, before reset.
    bool window(WindowMoments w){
        if(state_!=FeatureState::Collecting||!w.count||w.count>used_-count_||
           w.sum>uint64_t(w.count)*max_envelope||w.sum2>uint64_t(w.sum)*max_envelope||
           uint64_t(w.count)*w.sum2<uint64_t(w.sum)*w.sum||w.sum2<w.sum){reject();return false;}
        count_+=w.count;sum_+=w.sum;sum2_+=w.sum2;return true;
    }
    void gap(){reject();}
    void ownership_fault(){reject();state_=FeatureState::Fault;}
    bool finish(const BlockEvidence& e){
        if(state_==FeatureState::Fault)return false;
        if(!e.ownership_known){ownership_fault();return false;}
        if(state_!=FeatureState::Collecting||e.sequence!=key_.sequence||e.epoch!=key_.context.epoch||
           !e.complete||!e.immutable||!e.valid||used_!=key_.count||count_!=used_||
           !project_moments(count_,sum_,sum2_,result_.components)||!scope_.finish(result_.scope)){
            reject();return false;
        }
        result_.sequence=key_.sequence;state_=FeatureState::Available;return true;
    }
    bool read(uint32_t sequence,uint32_t epoch,Features& out)const{
        if(state_!=FeatureState::Available||sequence!=result_.sequence||epoch!=result_.scope.context.epoch)return false;
        out=result_;return true;
    }
};
static_assert(sizeof(FiniteCapture)<=864,"bounded finite reference");
} // namespace neptun::f12
