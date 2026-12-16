// SPDX-License-Identifier: GPL-2.0-or-later
#include "rx_cycle.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_indicator::rx_cycle;
int main(){
    Cycle c;Deferred m4;
    assert(c.stop()&&m4.idle());
    assert(!c.issue({},0,10)&&!c.issue({1,1},0,0)&&!c.issue({1,1},0,0x80000000u));
    unsigned published=0,discarded=0;
    for(uint32_t i=1;i<=100000;++i){
        const Token t{0x10001ULL+i/1000,i};
        const uint32_t now=0xffff0000u+i*17u;
        assert(c.issue(t,now,1000)&&m4.queue());
        assert(!c.issue(t,now,1000)&&!m4.queue());
        assert(!c.wake(uint16_t(t.epoch),i-1));
        assert(c.wake(uint16_t(t.epoch),i));
        assert(c.retire({t.epoch+65536,i},true)==Result::Ignore);
        assert(!c.expired(now+999));
        const bool stop=(i%3)==0;
        if(stop){assert(!c.stop()&&!c.stop());}
        assert(m4.claim()&&!m4.claim()&&m4.finish(true)&&!m4.finish(true));
        const auto result=c.retire(t,true);
        assert(result==(stop?Result::Discard:Result::Publish));
        if(stop)++discarded;else ++published;
        assert(c.retire(t,true)==Result::Ignore&&c.stop()&&m4.idle());
    }
    assert(c.issue({2,1},0xfffffff0u,32));
    assert(!c.expired(15)&&c.expired(16)&&!c.issue({2,2},16,32));
    assert(!c.reset(false)&&c.reset(true));
    assert(c.issue({3,1},0,100)&&!c.reset(true));
    assert(c.retire({3,1},false)==Result::Fault&&!c.stop()&&c.reset(true));
    assert(m4.queue()&&m4.claim()&&!m4.finish(false)&&!m4.queue());
    unsigned timing=0;
    for(uint32_t settle=5;settle<=200;++settle){
        for(uint32_t elapsed=0;elapsed<=250;++elapsed){
            const uint32_t start=0xffffff80u;
            assert(settle_remaining(start+elapsed,start,settle)==(elapsed>=settle?0:settle-elapsed));
            ++timing;
        }
    }
    // The actual finite IRQ latch: no lost early notification, duplicate
    // callback or TC+error in one IRQ may signal twice. Reset occurs only
    // on a new physically retired transaction, never from a competing ISR.
    unsigned irq_cases=0;
    for(unsigned length=1;length<=8;++length){
        for(unsigned pattern=0;pattern<(1u<<length);++pattern){
            volatile bool done=false,error=false;
            bool want_done=false,want_error=false;
            unsigned signals=0;
            for(unsigned i=0;i<length;++i){
                const bool failed=(pattern>>i)&1u;
                if(failed)want_error=true;else want_done=true;
                terminal_irq(done,error,failed,[&]{assert(done||error);++signals;});
                assert(done==want_done&&error==want_error&&signals==1);
            }
            ++irq_cases;
        }
    }
    unsigned split_cases=0;
    for(unsigned mask=0;mask<32;++mask){
        const bool quiet=mask&1,error=mask&2;
        const uint32_t lli=(mask&4)?16:0;
        const uint32_t control=0x88480000u|((mask&8)?1u:0u);
        const uint32_t end=0x10084000u,dest=end-((mask&16)?4u:0u);
        assert(split_complete(quiet,error,lli,control,dest,end)==(mask==1));
        ++split_cases;
    }
    std::printf("A09_SPLIT_DMA_RETIRE_HOST_PASS cases=%u\n",split_cases);
    std::printf("A09_RX_IRQ_LATCH_HOST_PASS cases=%u\n",irq_cases);
    std::printf("RX_CYCLE_HOST_PASS published=%u discarded=%u timing=%u\n",published,discarded,timing);
}
