#include "f12_feature_transaction.hpp"
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>
#include <algorithm>
using namespace neptun::f12;
static BlockEvidence proof(BlockKey k){return {k.sequence,k.context.epoch,true,true,true,true};}
static Features feed(FeatureTransaction& t,BlockKey k,const std::vector<uint16_t>& a,bool continuous){
    assert(k.count==a.size());assert(t.begin(k,continuous));
    Features sentinel;sentinel.sequence=777;assert(!t.read(k.sequence,k.context.epoch,sentinel)&&sentinel.sequence==777);
    for(auto x:a)assert(t.push(x));
    assert(t.finish(proof(k)));Features f;assert(t.read(k.sequence,k.context.epoch,f));return f;
}
int main(){
    Context c{1,4000000,100,300,10};
    std::mt19937 r(5721);FeatureTransaction t;uint64_t buckets=0,samples=0;
    for(unsigned n=1;n<=max_block;++n){
        std::vector<uint16_t> a(n);long double sum=0,s2=0;
        for(auto& x:a){x=uint16_t(r()%(max_envelope+1));sum+=x;s2+=static_cast<long double>(x)*x;}
        auto f=feed(t,{n,c,0,uint16_t(n)},a,false);samples+=n;
        assert(f.sequence==n&&f.scope.count==n&&f.scope.context.same(c));
        const long double dc=(sum/n)*(sum/n),ac=s2/n-dc;
        assert(std::abs(static_cast<long double>(f.components.dc_q8)-dc)<=0.5000001L);
        assert(std::abs(static_cast<long double>(f.components.ac_q8)-ac)<=0.5000001L);
        for(unsigned j=0;j<f.scope.bins;++j){auto mm=std::minmax_element(a.begin()+j*n/f.scope.bins,a.begin()+(j+1)*n/f.scope.bins);assert(f.scope.trace[j].lo==*mm.first&&f.scope.trace[j].hi==*mm.second);++buckets;}
        Features q;assert(t.read(n,1,q)&&q.components.dc_q8==f.components.dc_q8);assert(!t.read(n-1,1,q)&&q.sequence==n);assert(!t.read(n,2,q)&&q.sequence==n);
    }
    // Same adjacent input: independently sampled blocks cannot join a pulse.
    unsigned cases=0;
    for(bool continuity:{false,true}){
        FeatureTransaction x;
        auto f=feed(x,{1,c,0,3},{40,640,640},false);assert(!f.scope.timing.widths);
        f=feed(x,{2,c,3,2},{640,40},continuity);
        assert(f.scope.timing.widths==unsigned(continuity));
        if(continuity)assert(f.scope.timing.width_sum==3);
        ++cases;
    }
    for(unsigned fault=0;fault<10;++fault){
        FeatureTransaction x;
        feed(x,{1,c,0,3},{40,640,640},false);
        BlockKey k{2,c,3,2};assert(x.begin(k,true));assert(x.push(640));
        if(fault!=0)assert(x.push(40));
        auto p=proof(k);
        switch(fault){case 1:p.complete=false;break;case 2:p.immutable=false;break;case 3:p.valid=false;break;case 4:p.ownership_known=false;break;case 5:++p.sequence;break;case 6:++p.epoch;break;case 7:x.gap();break;case 8:assert(!x.push(40));break;case 9:assert(!x.begin(k,true));break;default:break;}
        assert(!x.finish(p));Features out;out.sequence=99;assert(!x.read(1,1,out)&&!x.read(2,1,out)&&out.sequence==99);
        if(fault==4){assert(x.state()==FeatureState::Fault);assert(!x.begin({3,c,5,2},false));x.gap();assert(x.state()==FeatureState::Fault);}
        else{auto f=feed(x,{3,c,5,2},{640,40},true);assert(!f.scope.timing.widths);}
        ++cases;
    }
    // A skipped sequence, sample index gap, or new context is not continuous.
    for(unsigned mode=0;mode<3;++mode){FeatureTransaction x;feed(x,{1,c,0,3},{40,640,640},false);BlockKey k{2,c,3,2};if(mode==0)++k.sequence;if(mode==1)++k.first;if(mode==2)++k.context.epoch;auto f=feed(x,k,{640,40},true);assert(!f.scope.timing.widths);++cases;}
    // Replayed and inconsistent epoch identities rejected; output revoked.
    FeatureTransaction x;feed(x,{1,c,0,2},{40,640},false);assert(!x.begin({1,c,2,1},true));
    auto c2=c;c2.high=301;assert(!x.begin({2,c2,2,1},true));++c2.epoch;
    feed(x,{2,c2,2,1},{40},true);assert(!x.begin({3,c,3,1},true));
    assert(!x.begin({3,c2,UINT64_MAX,1},true));assert(!x.begin({3,c2,3,0},true));
    assert(x.begin({UINT32_MAX,c2,3,1},false));assert(x.push(40));assert(x.finish({UINT32_MAX,2,true,true,true,true}));assert(!x.begin({1,c2,4,1},true));
    ++cases;
    std::printf("F12_FEATURE_TRANSACTION_PASS samples=%llu geometries=%u bins=%llu negative_context_cases=%u result=%zu state=%zu\n",(unsigned long long)samples,max_block,(unsigned long long)buckets,cases,sizeof(Features),sizeof(FeatureTransaction));
}
