// SPDX-License-Identifier: GPL-2.0-or-later
#include "f12_rx_owner_gate.hpp"
#include "f12_native_rx_owner.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace neptun::f12::rx_owner;
constexpr Quiet quiet{true,true,true,true,true,true};
Quiet mask(unsigned n){return {bool(n&1),bool(n&2),bool(n&4),bool(n&8),bool(n&16),bool(n&32)};}
Completion valid(Key k){return {k,quiet,Outcome::Valid,true,true,true};}
Completion absent(Key k,Outcome o){return {k,quiet,o,false,false,false};}
void started(Gate& g){assert(g.start(1,quiet));assert(g.begin({1,1},quiet));}
unsigned negative=0;
void faulted(Gate& g){assert(g.state()==State::Fault);assert(!g.readable({1,1},10,50));assert(!g.start(2,quiet));assert(!g.begin({2,2},quiet));assert(!g.complete(valid({1,1}),10));assert(!g.stop());assert(!g.retire(quiet,true));++negative;}
uint32_t simulate(unsigned gui_period){
    Gate g;assert(g.start(1,quiet));uint32_t digest=2166136261u,gui_reads=0;Key latest{};
    // Synthetic service events: unchanged across GUI polling patterns.
    // These ticks are test indices, not RF timing or a proposed dwell rate.
    for(uint32_t i=0;i<4096;++i){
        const Key k{1,i+1};assert(g.begin(k,quiet));
        if(gui_period&&i%gui_period==0)assert(!g.readable(latest,i,4));
        const auto outcome=i%7==0?Outcome::Gap:i%13==0?Outcome::Clipped:Outcome::Valid;
        assert(g.complete(outcome==Outcome::Valid?valid(k):absent(k,outcome),i));
        latest=k;
        if(gui_period&&i%gui_period==0){assert(g.readable(k,i,4)==(outcome==Outcome::Valid));++gui_reads;}
        digest=(digest^uint32_t(outcome))*16777619u;digest=(digest^k.sequence)*16777619u;
    }
    assert(g.stop());assert(g.retire(quiet,true));
    if(!gui_period)assert(!gui_reads);
    return digest;
}
int main(){
    // Every incomplete physical/transport evidence mask for start, begin,
    // complete and release. No inferred quiet in any path.
    for(unsigned m=0;m<63;++m){
        {Gate g;assert(!g.start(1,mask(m)));faulted(g);}
        {Gate g;assert(g.start(1,quiet));assert(!g.begin({1,1},mask(m)));faulted(g);}
        {Gate g;started(g);auto e=valid({1,1});e.quiet=mask(m);assert(!g.complete(e,10));faulted(g);}
        {Gate g;assert(g.start(1,quiet));assert(g.stop());assert(!g.retire(mask(m),true));faulted(g);}
    }
    for(unsigned m=0;m<7;++m){Gate g;started(g);auto e=valid({1,1});e.verified_record=m&1;e.private_copy=m&2;e.ack=m&4;assert(!g.complete(e,10));faulted(g);}
    for(auto o:{Outcome::Gap,Outcome::Clipped})for(unsigned m=1;m<8;++m){Gate g;started(g);auto e=absent({1,1},o);e.verified_record=m&1;e.private_copy=m&2;e.ack=m&4;assert(!g.complete(e,10));faulted(g);}
    {Gate g;started(g);auto e=absent({1,1},static_cast<Outcome>(255));assert(!g.complete(e,0));faulted(g);}
    {Gate g;started(g);assert(!g.complete(valid({2,1}),0));faulted(g);}
    {Gate g;started(g);assert(!g.complete(valid({1,2}),0));faulted(g);}
    {Gate g;started(g);assert(g.complete(valid({1,1}),0));assert(!g.complete(valid({1,1}),0));faulted(g);}
    {Gate g;started(g);assert(g.complete(valid({1,1}),0));assert(!g.begin({1,1},quiet));faulted(g);}
    {Gate g;assert(g.start(1,quiet));assert(g.stop());assert(!g.retire(quiet,false));faulted(g);}
    {Gate g;assert(g.start(1,quiet));assert(g.stop());assert(g.retire(quiet,true));assert(!g.start(1,quiet));faulted(g);}
    {Gate g;assert(g.start(1,quiet));assert(g.begin({1,UINT32_MAX},quiet));assert(g.complete(valid({1,UINT32_MAX}),0));assert(!g.begin({1,0},quiet));faulted(g);}
    // STOP while pending: do not release before actual completion, do not
    // present in-flight result, but require normal validated private copy+ACK.
    for(auto o:{Outcome::Valid,Outcome::Gap,Outcome::Clipped}){
        Gate g;started(g);assert(g.stop());assert(g.state()==State::StopPending);assert(!g.retire(quiet,true));assert(!g.begin({1,2},quiet));
        assert(g.complete(o==Outcome::Valid?valid({1,1}):absent({1,1},o),10));assert(g.state()==State::Stopping);assert(!g.readable({1,1},10,100));assert(g.retire(quiet,true));assert(g.start(2,quiet));assert(g.begin({2,2},quiet));
    }
    {Gate g;started(g);assert(g.complete(valid({1,1}),UINT32_MAX-2));assert(g.readable({1,1},1,5));assert(!g.readable({1,1},2,5));assert(!g.readable({1,1},1,0));assert(!g.readable({1,1},1,0x80000000));assert(!g.readable({2,1},1,5));assert(g.begin({1,2},quiet));assert(!g.readable({1,1},1,5));assert(g.complete(absent({1,2},Outcome::Gap),1));assert(!g.readable({1,2},1,5));}
    // The native caller passes request time, not collection time. Validate the
    // composed gate with delayed UI collection, inclusive expiry and tick wrap.
    unsigned freshness_cases=0;
    constexpr LegacyProof proof{true,true,true};
    for(uint32_t requested:{0u,1000u,UINT32_MAX-128u,UINT32_MAX}){
        for(uint32_t elapsed=0;elapsed<=1000u;++elapsed){
            const uint32_t collected=requested+elapsed;
            NativeOwner owner;
            assert(owner.open(proof)&&owner.resume(proof)&&owner.begin(1,proof));
            assert(owner.finish(1,proof,Outcome::Valid,true,requested));
            const bool expected=elapsed<250u;
            assert(fresh(requested,collected,250u)==expected);
            assert(owner.readable(1,collected,250u)==expected);
            assert(!owner.readable(2,collected,250u));
            assert(owner.pause(proof)&&!owner.readable(1,collected,250u));
            ++freshness_cases;
        }
    }
    assert(!fresh(0,0,0)&&!fresh(0,0,0x80000000u));
    std::printf("RX_OWNER_REQUEST_AGE_PASS cases=%u\n",freshness_cases);
    const auto oracle=simulate(0);for(unsigned p=1;p<=64;++p)assert(simulate(p)==oracle);
    std::printf("RX_OWNER_HOST_PASS evidence_masks=252 negative=%u synthetic_sessions=65 synthetic_transactions=%u digest=%08x gate_bytes=%zu\n",negative,65u*4096u,oracle,sizeof(Gate));
}
