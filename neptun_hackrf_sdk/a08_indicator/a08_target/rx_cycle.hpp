// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
namespace neptun_indicator::rx_cycle {
// Scheduling only: the existing CORE controller still owns the session,
// IPC identity, completion validation, and hardware resource lifecycle.
struct Token { uint64_t epoch{}; uint32_t transaction{}; };
constexpr bool same(Token a,Token b){return a.epoch==b.epoch&&a.transaction==b.transaction;}
constexpr bool valid(Token t){return t.epoch&&t.transaction;}
constexpr bool bounded_interval(uint32_t n){return n&&n<=0x7fffffffu;}
constexpr uint32_t settle_remaining(uint32_t now,uint32_t tuned,uint32_t settle){
    const uint32_t elapsed=now-tuned;
    return elapsed>=settle?0:settle-elapsed;
}
// Called only from the serialized, already locked DMA ISR callbacks.
// Latch every terminal flag, but notify the waiter only once per arm.
// A late error after TC must still dominate the physical stop snapshot.
template<class Signal> inline void terminal_irq(volatile bool& complete,volatile bool& error,
                                              bool failed,Signal signal){
   const bool first=!complete&&!error;
   if(failed)error=true;else complete=true;
   if(first)signal();
}
// A terminal IRQ may be coalesced. Final proof is independent of the
// count of callbacks: channel quiet, last descriptor consumed, no
// residual words, and destination advanced to the exact exclusive end.
constexpr bool split_complete(bool quiet,bool error,uint32_t lli,uint32_t control,
                              uint32_t destination,uint32_t end){
    return quiet&&!error&&!lli&&!(control&0xfffu)&&destination==end;
}
enum class Phase:uint8_t { Idle, Pending, Drain, Fault };
enum class Result:uint8_t { Ignore, Publish, Discard, Fault };
class Cycle {
public:
    Phase phase()const{return phase_;}
    Token token()const{return token_;}
    bool issue(Token t,uint32_t now,uint32_t deadline_ms){
        if(phase_!=Phase::Idle||!valid(t)||!bounded_interval(deadline_ms))return false;
        token_=t;issued_=now;deadline_=deadline_ms;phase_=Phase::Pending;return true;
    }
    // A stock SDK completion notification is only a wake-up hint. The
    // full epoch/transaction must be checked against the retired CORE record.
    bool wake(uint16_t gen,uint32_t seq)const{
        return (phase_==Phase::Pending||phase_==Phase::Drain)&&
            gen==uint16_t(token_.epoch)&&seq==token_.transaction;
    }
    bool stop(){
        if(phase_==Phase::Pending)phase_=Phase::Drain;
        return phase_==Phase::Idle;
    }
    Result retire(Token t,bool qualified){
        if((phase_!=Phase::Pending&&phase_!=Phase::Drain)||!same(t,token_))return Result::Ignore;
        if(!qualified){phase_=Phase::Fault;return Result::Fault;}
        const bool publish=phase_==Phase::Pending;
        phase_=Phase::Idle;token_={};return publish?Result::Publish:Result::Discard;
    }
    bool timed_out(uint32_t now)const{
        return (phase_==Phase::Pending||phase_==Phase::Drain)&&now-issued_>=deadline_;
    }
    bool expired(uint32_t now){
        if(timed_out(now))phase_=Phase::Fault;
        return phase_==Phase::Fault;
    }
    // Only after the existing owner has independently certified teardown.
    bool reset(bool released){
        if(!released||phase_==Phase::Pending||phase_==Phase::Drain)return false;
        phase_=Phase::Idle;token_={};return true;
    }
private:
    Token token_{};
    uint32_t issued_{},deadline_{};
    Phase phase_{Phase::Idle};
};
// One deferred event on the M4 dispatcher thread; no concurrent worker,
// no extra DMA owner. A STOP may claim queued work to drain it once.
class Deferred {
public:
    bool queue(){if(phase_!=Phase::Idle)return false;phase_=Phase::Pending;return true;}
    bool claim(){if(phase_!=Phase::Pending)return false;phase_=Phase::Drain;return true;}
    bool finish(bool retired){if(phase_!=Phase::Drain)return false;phase_=retired?Phase::Idle:Phase::Fault;return retired;}
    bool idle()const{return phase_==Phase::Idle;}
private:
    Phase phase_{Phase::Idle};
};
}
