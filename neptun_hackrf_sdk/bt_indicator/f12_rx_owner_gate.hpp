// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
// Serialized lifecycle model for finite laboratory measurements. No radio,
// DMA, timers, scheduling rate or peripheral access. All evidence comes from
// the existing qualified owner. Calls require one serialized executor.
namespace neptun::f12::rx_owner {
// Age belongs to the acquired data, not to the later display/ACK operation.
// Unsigned elapsed ticks handle a single wrap; caller bounds the lifetime.
constexpr bool fresh(uint32_t acquired_not_before,uint32_t now,uint32_t max_age){
    return max_age&&max_age<0x80000000u&&uint32_t(now-acquired_not_before)<max_age;
}
struct Key {
    uint32_t epoch=0, sequence=0;
    constexpr bool same(Key b) const {return epoch==b.epoch&&sequence==b.sequence;}
};
struct Quiet {
    bool owner=false, worker=false, peripheral=false, callbacks=false, publisher=false, ipc=false;
    constexpr bool verified() const {return owner&&worker&&peripheral&&callbacks&&publisher&&ipc;}
};
enum class State:uint8_t { Idle, Ready, Pending, StopPending, Stopping, Fault };
enum class Outcome:uint8_t { Valid, Gap, Clipped };
struct Completion {
    Key key{};
    Quiet quiet{};
    Outcome outcome=Outcome::Gap;
    bool verified_record=false, private_copy=false, ack=false;
};
class Gate {
    Key active_{}, visible_{};
    uint32_t last_=0, acquired_not_before_=0;
    State state_=State::Idle;
    void invalidate(){visible_={};}
    bool reject(){invalidate();state_=State::Fault;return false;}
public:
    Gate()=default;
    Gate(const Gate&)=delete;
    Gate& operator=(const Gate&)=delete;
    State state()const{return state_;}
    bool fault(){return reject();}
    // A new context must be explicitly established by the native owner.
    bool start(uint32_t epoch,Quiet q){
        if(state_==State::Fault)return false;
        if(state_!=State::Idle)return false;
        if(!q.verified()||!epoch||epoch<=active_.epoch)return reject();
        active_={epoch,0};invalidate();state_=State::Ready;return true;
    }
    bool begin(Key k,Quiet q){
        if(state_!=State::Ready)return false;
        if(!q.verified()||k.epoch!=active_.epoch||!k.sequence||k.sequence<=last_)return reject();
        active_=k;last_=k.sequence;invalidate();state_=State::Pending;return true;
    }
    bool complete(const Completion& e,uint32_t acquired_not_before){
        if(state_==State::Fault)return false;
        if(state_!=State::Pending&&state_!=State::StopPending)return reject();
        if(!e.key.same(active_)||!e.quiet.verified())return reject();
        const bool valid=e.outcome==Outcome::Valid;
        if(valid){if(!e.verified_record||!e.private_copy||!e.ack)return reject();}
        else if((e.outcome!=Outcome::Gap&&e.outcome!=Outcome::Clipped)||e.verified_record||e.private_copy||e.ack)return reject();
        const bool stopping=state_==State::StopPending;
        state_=stopping?State::Stopping:State::Ready;
        invalidate();
        if(valid&&!stopping){visible_=active_;acquired_not_before_=acquired_not_before;}
        return true;
    }
    bool stop(){
        invalidate();
        if(state_==State::Fault)return false;
        if(state_==State::Ready)state_=State::Stopping;
        else if(state_==State::Pending)state_=State::StopPending;
        return true;
    }
    // Positive lease retirement evidence, never just a timeout or null IPC.
    bool retire(Quiet q,bool lease_released){
        if(state_!=State::Stopping)return false;
        if(!q.verified()||!lease_released)return reject();
        invalidate();state_=State::Idle;return true;
    }
    // Read permission only: GUI cannot mutate acquisition state. Caller reads
    // an existing PRIVATE snapshot in the same serialized executor, never an
    // M4 slot. No cross-thread safety or real hardware proof is implied.
    bool readable(Key k,uint32_t now,uint32_t max_age)const{
        return state_==State::Ready&&visible_.sequence&&visible_.same(k)&&
               fresh(acquired_not_before_,now,max_age);
    }
};
static_assert(sizeof(Gate)<=32,"bounded owner gate");
}
