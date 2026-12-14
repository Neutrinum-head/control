#include "f12_ipc_payload.hpp"
#include "f12_capture_observer.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace neptun::f12;
using namespace neptun::f12::ipc;
static void equal(const Features& a,const Features& b){
    assert(a.sequence==b.sequence&&a.scope.context.same(b.scope.context)&&a.scope.first==b.scope.first&&a.scope.count==b.scope.count&&a.scope.bins==b.scope.bins);
    assert(a.components.dc_q8==b.components.dc_q8&&a.components.ac_q8==b.components.ac_q8);
    const auto& x=a.scope.timing;const auto& y=b.scope.timing;
    assert(x.width_sum==y.width_sum&&x.period_sum==y.period_sum&&x.period_min==y.period_min&&x.period_max==y.period_max&&x.widths==y.widths&&x.periods==y.periods&&x.saturated==y.saturated);
    for(unsigned k=0;k<scope_bins;++k)assert(a.scope.trace[k].lo==b.scope.trace[k].lo&&a.scope.trace[k].hi==b.scope.trace[k].hi);
}
int main(){
    FeatureTransaction tx;Slot slot;std::mt19937 rng(12059);unsigned cases=0,bits=0,negative=0;Features last{};
    for(unsigned seq=1;seq<=2048;++seq){
        const unsigned n=seq&1?398:2034;const Context ctx{seq,4000000u,uint16_t(seq%256),uint16_t(600+seq%256),10};
        const BlockEvidence e{seq,seq,true,true,true,true};
        assert(tx.begin({seq,ctx,0,uint16_t(n)},false));
        for(unsigned i=0;i<n;++i){const uint16_t a=seq%4==0?0:seq%4==1?max_envelope:seq%4==2?uint16_t((i%31)<7?1000:0):uint16_t(rng()%(max_envelope+1));assert(tx.push(a));}
        assert(tx.finish(e));Features f{};assert(tx.read(seq,seq,f));Payload p{};Descriptor d{};
        assert(encode(f,p));describe(p,seq,seq,d);assert(verify(d,p,seq,seq));Features r{};assert(decode(p,seq,ctx,r));equal(f,r);
        assert(slot.publish(f,e));assert(!slot.publish(f,e));assert(slot.read(seq,ctx,e,r));equal(f,r);
        assert(!slot.retire(seq,seq,false));assert(!slot.retire(seq+1,seq,true));assert(slot.retire(seq,seq,true));assert(!slot.read(seq,ctx,e,r));assert(!slot.publish(f,e));
        // Exhaustive one-bit mutations for every byte on 8 diverse captures.
        if(seq<=8){for(unsigned j=0;j<payload_bytes*8;++j){auto q=p;q.b[j/8]^=uint8_t(1u<<(j%8));assert(!verify(d,q,seq,seq));++bits;}
        for(unsigned j=0;j<descriptor_bytes*8;++j){auto q=d;q.b[j/8]^=uint8_t(1u<<(j%8));assert(!verify(q,p,seq,seq));++bits;}}
        last=f;++cases;
    }
    Payload p{};assert(encode(last,p));const auto ctx=last.scope.context;const auto seq=last.sequence;Features unchanged=last;
    auto bad=[&](unsigned pos,uint32_t value,unsigned size){auto q=p;if(size==1)q.b[pos]=uint8_t(value);else if(size==2)put16(q.b+pos,value);else put32(q.b+pos,value);Descriptor d{};describe(q,seq,ctx.epoch,d);assert(verify(d,q,seq,ctx.epoch));assert(!decode(q,seq,ctx,unchanged));equal(last,unchanged);++negative;};
    bad(0,0,1);bad(2,2,1);bad(3,1,1);bad(4,seq+1,4);bad(8,ctx.epoch+1,4);bad(12,2048,2);bad(14,ctx.high,2);bad(16,0,2);bad(18,101,1);bad(19,1,1);bad(20,UINT32_MAX,4);bad(24,UINT32_MAX,4);bad(28,UINT32_MAX,4);bad(32,UINT32_MAX,4);bad(36,65535,2);bad(38,65535,2);bad(40,65535,2);bad(42,65535,2);bad(44,20000000,4);bad(48,0xffff,2);bad(50,255,1);
    // Positive evidence required independently; fail-stop on unknown ownership.
    Slot s;BlockEvidence e{seq,ctx.epoch,true,true,true,true};assert(s.publish(last,e));auto x=e;x.ownership_known=false;assert(!s.read(seq,ctx,x,unchanged));x=e;x.complete=false;assert(!s.read(seq,ctx,x,unchanged));x=e;x.immutable=false;assert(!s.read(seq,ctx,x,unchanged));x=e;x.valid=false;assert(!s.read(seq,ctx,x,unchanged));assert(!s.read(seq+1,ctx,e,unchanged));auto c=ctx;++c.epoch;assert(!s.read(seq,c,e,unchanged));s.ownership_fault();assert(!s.read(seq,ctx,e,unchanged));assert(!s.retire(seq,ctx.epoch,true));assert(!s.publish(last,e));equal(last,unchanged);
    Slot epoch_slot;assert(epoch_slot.publish(last,e));assert(epoch_slot.retire(seq,ctx.epoch,true));auto changed=last;++changed.sequence;++changed.scope.context.high;auto ce=e;++ce.sequence;assert(!epoch_slot.publish(changed,ce));changed.scope.context.epoch++;ce.epoch++;assert(epoch_slot.publish(changed,ce));
    std::printf("F12_IPC_PASS roundtrip=%u single_bit=%u rechecksummed_invalid=%u payload=%zu descriptor=%zu slot_host=%zu\n",cases,bits,negative,sizeof(Payload),sizeof(Descriptor),sizeof(Slot));
}
