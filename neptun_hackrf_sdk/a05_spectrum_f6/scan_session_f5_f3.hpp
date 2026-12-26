// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>

// Pure scheduler contract for a future persistent RX session.
// All events are serialized by its owner. Hardware observations and barriers
// belong to the adapter; this class never claims DMA has stopped on its own.
namespace neptun_scan {
// SysTick runs at core clock, 1 kHz. Reject any wrap, stopped counter,
// changed clock configuration or copy taking >=1/16 tick (62.5 us).
constexpr bool copy_window(uint32_t before,uint32_t after,uint32_t ctrl,uint32_t budget){
    return (ctrl&0x10007u)==7u&&before>after&&before-after<budget;
}
enum class Phase:uint8_t {Idle,Running,Stopping,Fault};
enum class State:uint8_t {Free,Copying,Ready,Dsp};
struct Token {
    uint32_t epoch{},seq{},attempt{};
    uint8_t block{},slot{};
    bool operator==(const Token& b)const{
        return epoch==b.epoch&&seq==b.seq&&attempt==b.attempt&&block==b.block&&slot==b.slot;
    }
};
struct Slot {State state{State::Free};Token token{};uint8_t total{};};
struct StopEvidence {
    bool dma_idle{},sgpio_disabled{},callbacks_retired{},worker_stopped{},publisher_stopped{};
    bool complete()const{return dma_idle&&sgpio_disabled&&callbacks_retired&&worker_stopped&&publisher_stopped;}
};
class Scheduler {
public:
    Phase phase{Phase::Idle};
    uint32_t epoch{},next_seq{},capture_seq{},captured_seq{},dsp_seq{},result_seq{};
    uint8_t total{},captured{},processed{};
    uint32_t attempts{};
    Slot slots[2]{};
    bool start(uint32_t e){
        if(phase!=Phase::Idle||!e||e<=epoch)return false;
        epoch=e;next_seq=dsp_seq=1;capture_seq=captured_seq=result_seq=0;
        total=captured=processed=0;attempts=0;
        phase=Phase::Running;return true;
    }
    // Called ONLY after M0 acknowledges the new RF epoch and the hardware
    // adapter discards every buffer overlapping retune and settling.
    bool arm(uint32_t e,uint32_t seq,unsigned n){
        if(phase!=Phase::Running||e!=epoch||capture_seq||!seq||seq!=next_seq||
           seq==UINT32_MAX||(n!=1&&n!=2&&n!=4&&n!=8))return false;
        capture_seq=seq;total=uint8_t(n);captured=0;return true;
    }
    bool begin_copy(Token& t){
        if(phase!=Phase::Running||!capture_seq||captured>=total)return false;
        // At most one copy in progress, preserving block order.
        for(const auto& s:slots)if(s.state==State::Copying)return false;
        for(unsigned i=0;i<2;++i)if(slots[i].state==State::Free){
            if(attempts==UINT32_MAX){phase=Phase::Fault;return false;}
            t={epoch,capture_seq,++attempts,captured,uint8_t(i)};
            slots[i]={State::Copying,t,total};return true;
        }
        return false; // backpressure: drop raw ring block, never overwrite DSP
    }
    bool finish_copy(const Token& t,bool coherent){
        if(!matches(t,State::Copying))return false;
        auto& s=slots[t.slot];
        if(phase!=Phase::Running||!coherent){s={};return true;}
        if(t.seq!=capture_seq||t.block!=captured){phase=Phase::Fault;return false;}
        s.state=State::Ready;
        if(++captured==total){captured_seq=capture_seq;capture_seq=0;++next_seq;}
        return true;
    }
    // Exactly one DSP owner and one immutable unpublished result at a time.
    bool take_dsp(Token& t){
        if(phase!=Phase::Running||result_seq)return false;
        for(const auto& s:slots)if(s.state==State::Dsp)return false;
        for(auto& s:slots)if(s.state==State::Ready&&s.token.seq==dsp_seq&&s.token.block==processed){
            t=s.token;s.state=State::Dsp;return true;
        }
        return false;
    }
    bool finish_dsp(const Token& t,bool valid){
        if(!matches(t,State::Dsp))return false;
        auto& s=slots[t.slot];const auto count=s.total;s={};
        if(phase!=Phase::Running)return true;
        if(!valid||t.seq!=dsp_seq||t.block!=processed){phase=Phase::Fault;return false;}
        if(++processed==count){result_seq=dsp_seq;processed=0;++dsp_seq;}
        return true;
    }
    // Cancel an unfulfilled speculative arm or one fully copied block
    // before DSP has accepted it. Never cancel an owned/copying slot.
    bool cancel_empty(uint32_t seq){
        if(phase!=Phase::Running||capture_seq!=seq||captured)return false;
        for(const auto& a:slots)if(a.state==State::Copying)return false;
        capture_seq=0;total=0;return true;
    }
    bool discard_prefetch(uint32_t seq){
        if(phase!=Phase::Running||seq!=dsp_seq||processed)return false;
        for(const auto& a:slots)if(a.state!=State::Free&&
            (a.state!=State::Ready||a.token.seq!=seq))return false;
        if(capture_seq==seq&&captured==0){capture_seq=0;total=0;return true;}
        if(!capture_seq&&captured_seq==seq&&next_seq==seq+1&&total==1){
            for(auto& a:slots)if(a.state==State::Ready)a={};
            next_seq=seq;captured_seq=seq-1;captured=total=0;return true;
        }
        return false;
    }
    bool acknowledge(uint32_t e,uint32_t seq){
        if(phase!=Phase::Running||e!=epoch||!seq||seq!=result_seq)return false;
        result_seq=0;return true;
    }
    bool stop(uint32_t e){
        if(e!=epoch||phase!=Phase::Running)return false;
        phase=Phase::Stopping;capture_seq=0;result_seq=0;
        for(auto& s:slots)if(s.state==State::Ready)s={};
        return true;
    }
    // STOP is a separate physical contract, never inferred from TILE READY.
    bool confirm_stop(uint32_t e,const StopEvidence& evidence){
        if(e!=epoch||phase!=Phase::Stopping||!evidence.complete())return false;
        for(const auto& s:slots)if(s.state!=State::Free)return false;
        phase=Phase::Idle;return true;
    }
private:
    bool matches(const Token& t,State state)const{
        return t.epoch==epoch&&t.slot<2&&slots[t.slot].state==state&&slots[t.slot].token==t;
    }
};
} // namespace neptun_scan
