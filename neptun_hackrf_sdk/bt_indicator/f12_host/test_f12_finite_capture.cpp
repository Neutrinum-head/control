#include "f12_finite_capture.hpp"
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>
#include <algorithm>
using namespace neptun::f12;
static const Context c{1,4000000,100,300,10};
static BlockEvidence proof(unsigned seq){return {seq,1,true,true,true,true};}
static Features run(FiniteCapture& f,unsigned seq,const std::vector<uint16_t>& v,unsigned width){
    assert(f.begin({seq,c,0,uint16_t(v.size())}));
    for(unsigned j=0;j<v.size();){WindowMoments w{};
        for(unsigned k=0;k<width&&j<v.size();++k,++j){auto a=v[j];assert(f.sample(a));++w.count;w.sum+=a;w.sum2+=uint32_t(a)*a;}
        assert(f.window(w));
    }
    assert(f.finish(proof(seq)));Features x;assert(f.read(seq,1,x));return x;
}
int main(){
    FiniteCapture f;std::mt19937 rng(59012);unsigned seq=0;uint64_t samples=0,bins=0;
    for(unsigned n:{398u,2034u})for(unsigned trial=0;trial<1024;++trial){
        std::vector<uint16_t> v(n);long double a=0,b=0;
        for(auto& x:v){x=uint16_t(rng()%(max_envelope+1));a+=x;b+=static_cast<long double>(x)*x;}
        const auto x=run(f,++seq,v,n==398?398:339);samples+=n;
        const auto dc=(a/n)*(a/n),ac=b/n-dc;
        assert(std::abs(static_cast<long double>(x.components.dc_q8)-dc)<=0.5000001L);
        assert(std::abs(static_cast<long double>(x.components.ac_q8)-ac)<=0.5000001L);
        for(unsigned j=0;j<x.scope.bins;++j){auto mm=std::minmax_element(v.begin()+j*n/x.scope.bins,v.begin()+(j+1)*n/x.scope.bins);assert(x.scope.trace[j].lo==*mm.first&&x.scope.trace[j].hi==*mm.second);++bins;}
        // Independent reference from the earlier implementation.
        FeatureTransaction ref;assert(ref.begin({seq,c,0,uint16_t(n)},false));for(auto a0:v)assert(ref.push(a0));assert(ref.finish(proof(seq)));Features y;assert(ref.read(seq,1,y));
        assert(x.components.dc_q8==y.components.dc_q8&&x.components.ac_q8==y.components.ac_q8);
        assert(x.scope.timing.width_sum==y.scope.timing.width_sum&&x.scope.timing.period_sum==y.scope.timing.period_sum&&x.scope.timing.widths==y.scope.timing.widths&&x.scope.timing.periods==y.scope.timing.periods);
    }
    FiniteCapture g;auto a=run(g,1,{0,500,500},3);assert(!a.scope.timing.widths);a=run(g,2,{500,0},2);assert(!a.scope.timing.widths);
    unsigned negative=0;
    for(unsigned mode=0;mode<12;++mode){FiniteCapture h;run(h,1,{0,500,0},3);assert(h.begin({2,c,3,2}));auto p=proof(2);assert(h.sample(100));if(mode!=0)assert(h.sample(200));
        switch(mode){case 1:assert(!h.window({3,300,50000}));break;case 2:assert(!h.window({2,300,1}));break;case 3:assert(!h.window({0,0,0}));break;case 4:assert(!h.window({2,6000,50000}));break;case 5:assert(h.window({2,300,50000}));assert(!h.window({2,300,50000}));break;case 6:p.complete=false;break;case 7:p.immutable=false;break;case 8:p.valid=false;break;case 9:p.ownership_known=false;break;case 10:++p.sequence;break;case 11:++p.epoch;break;default:break;}
        if(mode>=6){assert(h.window({2,300,50000}));}assert(!h.finish(p));Features sentinel{};sentinel.sequence=999;assert(!h.read(1,1,sentinel)&&!h.read(2,1,sentinel)&&sentinel.sequence==999);if(mode==9){h.gap();assert(h.state()==FeatureState::Fault);assert(!h.begin({3,c,5,1}));}++negative;
    }
    std::printf("F12_FINITE_CAPTURE_PASS samples=%llu captures=%u bins=%llu negative=%u state=%zu\n",(unsigned long long)samples,seq,(unsigned long long)bins,negative,sizeof(FiniteCapture));
}
