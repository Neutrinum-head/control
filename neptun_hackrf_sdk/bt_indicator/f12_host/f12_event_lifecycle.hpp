// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
// Transport-independent lifecycle for a serialized laboratory event consumer.
// No timer, ISR, RF, DMA, message queue or threading implementation.
// All methods must be called by one serialized executor; event IDs are values,
// not pointers. External source must be retired before object destruction.
namespace neptun::f12::events {
struct Ticket { uint32_t generation=0, sequence=0; };
enum class State:uint8_t { Idle, Ready, Queued, Active, Draining, Fault };
class Lifecycle {
    uint32_t generation_=0, sequence_=0;
    State state_=State::Idle;
    bool current(Ticket t) const { return t.generation==generation_&&t.sequence==sequence_&&sequence_!=0; }
    bool fault(){state_=State::Fault;return false;}
public:
    Lifecycle()=default;
    Lifecycle(const Lifecycle&)=delete;
    Lifecycle& operator=(const Lifecycle&)=delete;
    State state() const { return state_; }
    bool open(){
        if(state_!=State::Idle)return false;
        if(generation_==UINT32_MAX)return fault();
        ++generation_;sequence_=0;state_=State::Ready;return true;
    }
    // Reserve exactly one notification. Call transport_failed on failed enqueue.
    bool reserve(Ticket& out){
        if(state_!=State::Ready)return false;
        if(sequence_==UINT32_MAX)return fault();
        ++sequence_;out={generation_,sequence_};state_=State::Queued;return true;
    }
    bool transport_failed(Ticket t){
        if(state_!=State::Queued||!current(t))return false;
        state_=State::Ready;return true;
    }
    // Late and duplicate notifications are harmless; never start an operation.
    bool dispatch(Ticket t){
        if(state_!=State::Queued||!current(t))return false;
        state_=State::Active;return true;
    }
    bool complete(Ticket t,bool qualified_completion){
        if((state_!=State::Active&&state_!=State::Draining)||!current(t))return false;
        if(!qualified_completion)return fault();
        state_=state_==State::Draining?State::Idle:State::Ready;return true;
    }
    bool stop(){
        if(state_==State::Fault)return false;
        if(state_==State::Active||state_==State::Draining)state_=State::Draining;
        else state_=State::Idle;
        return true;
    }
    // Idle alone is insufficient to destroy a native callback target.
    bool destroy_allowed(bool source_retired,bool owner_released)const{
        return state_==State::Idle&&source_retired&&owner_released;
    }
};
static_assert(sizeof(Lifecycle)<=12,"bounded event lifecycle");
}
