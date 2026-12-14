// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "f12_rx_owner_gate.hpp"
// Adapter for the existing serialized #59 M0 executor. The image lease is
// distinct from the operator's radio START/STOP. No second IPC sender.
namespace neptun::f12::rx_owner {
struct LegacyProof {
    bool image_owned=false;
    bool qualified_quiet=false;
    bool ipc_idle=false;
    // The four capture-retirement fields come from ONE composite proof:
    // #59's qualified adapter and matching final RX status, not four new
    // observations. Cold start uses the initialized image's idle contract.
    Quiet quiet()const{return {image_owned,qualified_quiet,qualified_quiet,
                               qualified_quiet,qualified_quiet,ipc_idle};}
};
class NativeOwner {
    Gate gate_{};
    uint32_t epoch_=0,active_=0;
    bool running_=false;
    bool reject(){running_=false;return gate_.fault();}
public:
    NativeOwner()=default;
    NativeOwner(const NativeOwner&)=delete;
    NativeOwner& operator=(const NativeOwner&)=delete;
    State state()const{return gate_.state();}
    bool fault(){return reject();}
    bool open(LegacyProof p){
        if(running_||epoch_==UINT32_MAX||gate_.state()!=State::Idle)return reject();
        if(!gate_.start(++epoch_,p.quiet()))return reject();
        active_=0;return true;
    }
    bool resume(LegacyProof p){
        if(running_||gate_.state()!=State::Ready||!p.quiet().verified())return reject();
        active_=0;running_=true;return true;
    }
    bool begin(uint32_t seq,LegacyProof p){
        if(!running_||!gate_.begin({epoch_,seq},p.quiet()))return reject();
        active_=seq;return true;
    }
    bool finish(uint32_t seq,LegacyProof p,Outcome outcome,bool copied_and_acked,uint32_t acquired_not_before){
        if(!running_||seq!=active_||!gate_.complete({{epoch_,seq},p.quiet(),outcome,
                            copied_and_acked,copied_and_acked,copied_and_acked},acquired_not_before))return reject();
        if(outcome!=Outcome::Valid)active_=0;
        return true;
    }
    // STOP follows the explicit native completion barrier and ACK.
    // An unexpected reentrant STOP is a fault, not a release.
    bool pause(LegacyProof p){
        if(gate_.state()!=State::Ready||!p.quiet().verified())return reject();
        running_=false;active_=0;return true;
    }
    void invalidate(){active_=0;}
    bool readable(uint32_t seq,uint32_t now,uint32_t max_age)const{
        return running_&&seq==active_&&gate_.readable({epoch_,seq},now,max_age);
    }
    bool begin_exit(LegacyProof p){
        if(!pause(p)||!gate_.stop()||gate_.state()!=State::Stopping)return reject();
        return true;
    }
    // Postcondition of existing shutdown checks, including cleared owned
    // channel and ready flag. Not a separate hardware observation.
    bool finish_exit(bool shutdown_verified){
        if(!shutdown_verified||!gate_.retire({true,true,true,true,true,true},true))return reject();
        return true;
    }
};
static_assert(sizeof(NativeOwner)<=48,"bounded native owner");
}
