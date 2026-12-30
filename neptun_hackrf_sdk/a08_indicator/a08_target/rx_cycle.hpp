// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include "band_plan.hpp"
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
// M4 sleeps the entire requested delay before arming DMA. At 1 kHz
// tick resolution, delay-1 ticks is a conservative lower bound on
// elapsed wall time even at a tick boundary. Never restamp on reuse.
inline uint64_t capture_oldest(uint64_t submitted,uint32_t delay_ms){
    const uint64_t elapsed=delay_ms>1?uint64_t(delay_ms-1)*1000u:0;
    return submitted<=UINT64_MAX-elapsed?submitted+elapsed:submitted;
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
// Policy only: retain the existing path outside the fixed-gain, muted
// whole-band AVG1 case. Muted plus one channel does not imply contiguous IQ.
constexpr bool solo_pair(bool only,bool whole,bool muted,bool fixed,bool avg1){
    return only&&whole&&muted&&fixed&&avg1;
}
// An early same-channel scan is permitted only on an uninterrupted turn.
// With multiple active channels, leave selection to the ordinary MUX.
constexpr bool scan_same_turn(bool only,bool solo_pair_active,bool muted){
    return only&&!solo_pair_active&&muted;
}
// Two immutable slots. A DMA destination is never a DSP source.
// A failed retirement does not release the physical owner.
class Pair {
    static constexpr unsigned none=2;
    uint8_t dma_{none},ready_{none},dsp_{none};
public:
    bool arm(unsigned i){
        if(i>=none||dma_!=none||ready_!=none||i==dsp_)return false;
        dma_=uint8_t(i);return true;
    }
    bool pending()const{return dma_!=none;}
    bool retire(bool complete,bool quiet){
        if(!pending()||!quiet)return false;
        ready_=complete?dma_:none;dma_=none;return true;
    }
    bool take(unsigned i){
        if(i>=none||ready_!=i||dsp_!=none)return false;
        dsp_=uint8_t(i);ready_=none;return true;
    }
    bool release(unsigned i){
        if(i>=none||dsp_!=i)return false;
        dsp_=none;return true;
    }
};
// A shared IQ source must cover the ENTIRE requested filter passband in
// the same conservative central half of the sampled spectrum used by the
// finite band planner. No widening or extrapolation from out-of-band IQ.
// Signed offset is positive for a channel above the physical RF center.
// A wider centered full-rate visit may reuse an identical center only.
// Bias [-room,+room] into [0,2*room]. Unsigned subtraction wraps for
// points below the lower edge, rejecting them before any narrowing.
inline bool covers(uint64_t center,uint64_t mid,uint32_t rate,uint32_t width,int32_t& offset){
#if !defined(NEPTUN_RF_CAL_ROLE)
    if(width>rate/2){
        offset=0;
        return rate==20000000u&&width<=band_plan::centered_full_rate_width&&mid==center;
    }
#endif
    const uint32_t room=rate/4u-(width+1u)/2u;
    const uint64_t position=mid+room-center;
    if(position>2u*room)return false;
    offset=int32_t(position)-int32_t(room);
    return true;
}
inline bool iq_offset(uint64_t center,uint64_t lo,uint64_t hi,uint32_t rate,
                      uint32_t width,int32_t& offset){
    offset=0;
    if((rate!=5000000u&&rate!=10000000u&&rate!=20000000u)||
       lo>=hi||hi>7000000000ULL||center>7000000000ULL||
       width<(rate+255u)/256u||width>rate/2||hi-lo>width)return false;
    return covers(center,lo+(hi-lo)/2,rate,width,offset);
}
// Fresh group nomination uses only already admissible native channel centers.
struct GroupOffer {
#if !defined(__ARM_ARCH_7EM__) && !defined(NEPTUN_RF_CAL_ROLE)
    // Only complete, eligible entries are read. Avoid zeroing all six
    // before populating the eligible subset in ControllerView::group_leader.
    uint64_t center;
    uint32_t width,rate,analog;
    uint16_t settle;
#else
    uint64_t center{};
    uint32_t width{},rate{},analog{};
    uint16_t settle{};
#endif
};
inline bool multiple_pending(uint8_t mask){return (mask&(mask-1u))!=0;}
inline unsigned group_popcount(uint8_t bits){
    unsigned n=0;while(bits){bits&=uint8_t(bits-1u);++n;}return n;
}
#if defined(__ARM_ARCH_6M__) && defined(NEPTUN_D16_LOCAL) && !defined(NEPTUN_RF_CAL_ROLE)
__attribute__((optimize("no-move-loop-invariants")))
#endif
inline uint8_t group_coverage(const GroupOffer* offers,unsigned count,uint8_t eligible,unsigned i){
    if(!(eligible&(1u<<i)))return 0;
    const auto& a=offers[i];
    uint8_t hits=uint8_t(1u<<i);
    for(unsigned j=0;j<count;++j){
        if(!(eligible&(1u<<j))||j==i)continue;
        const auto& b=offers[j];
        if(a.rate!=b.rate||a.analog!=b.analog||a.settle<b.settle)continue;
        int32_t offset=0;
        if(a.center==b.center||((a.analog&255u)!=2u&&covers(a.center,b.center,a.rate,b.width,offset)))
            hits|=uint8_t(1u<<j);
    }
    return hits;
}
inline unsigned group_leader(const GroupOffer* offers,unsigned count,uint8_t eligible,unsigned anchor){
    if(anchor>=count||!(eligible&(1u<<anchor)))return anchor;
    const uint8_t original=group_coverage(offers,count,eligible,anchor);
#if !defined(__ARM_ARCH_7EM__) && !defined(NEPTUN_RF_CAL_ROLE)
    // Strictly higher coverage is required; if all eligible offers are
    // already covered nothing can displace the anchor.
    if(original==eligible)return anchor;
#endif
    unsigned best=anchor,score=group_popcount(original);
    for(unsigned j=0;j<count;++j){
        if(!(eligible&(1u<<j))||j==anchor)continue;
        const auto hits=group_coverage(offers,count,eligible,j);
        // Never displace the anchor or discard an already covered member.
        if((hits&original)!=original)continue;
        const auto n=group_popcount(hits);
        if(n>score){score=n;best=j;}
    }
    return best;
}
// Raw observation reuse is restricted to one round, unchanged geometry,
// RF readback and a short age. The source time is never refreshed on reuse.
// For raw IQ groups, lo is the physical center and hi is zero (not a channel band).
struct ReuseKey {
    uint64_t lo{},hi{};
    uint32_t rate{},bandwidth{},analog{};
    bool same(const ReuseKey& o)const{
        return lo==o.lo&&hi==o.hi&&rate==o.rate&&bandwidth==o.bandwidth&&analog==o.analog;
    }
};
struct ReuseWindow {
    uint64_t oldest{};
    uint32_t source{};
    uint8_t seen{};
    void clear(){source=0;seen=0;}
    bool fresh(unsigned index,uint64_t now,uint64_t max_age)const{
        return source&&max_age&&index<8&&!(seen&(1u<<index))&&
            now>=oldest&&now-oldest<=20000&&now-oldest<=max_age;
    }
    void mark(unsigned index){if(index<8)seen|=uint8_t(1u<<index);}
};
// Membership is per full visit round, not per cached block. An early
// cache hit cannot suppress the next round or consume an unrelated channel.
struct VisitRound {
    uint8_t visited{};
    void clear(){visited=0;}
    void mark(unsigned index){visited|=uint8_t(1u<<index);}
    uint8_t pending(uint8_t enabled) const{return uint8_t(enabled&~visited);}
};
template<class Eligible>
inline unsigned scan_round(unsigned start,unsigned count,uint8_t pending,Eligible eligible){
    for(unsigned left=count;left;--left){
        if((pending&(1u<<start))&&eligible(start))return start;
        if(++start==count)start=0;
    }
    return count;
}
struct ReuseGroup : ReuseWindow {
    ReuseKey key{};
    uint32_t settled_ticks{};
    bool eligible(const ReuseKey& k,unsigned index,uint64_t now,uint64_t max_age,uint32_t required=0)const{
        return settled_ticks>=required&&key.same(k)&&fresh(index,now,max_age);
    }
    void begin(const ReuseKey& k,unsigned index,uint64_t time,uint32_t settled=0){
        clear();key=k;oldest=time;settled_ticks=settled;
        if(index<8)seen=uint8_t(1u<<index);
    }
};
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
