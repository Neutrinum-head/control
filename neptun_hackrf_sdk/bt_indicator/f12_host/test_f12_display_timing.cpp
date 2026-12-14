#include "f12_display_timing.hpp"
#include "f12_ipc_payload.hpp"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <vector>
using namespace neptun::f12;
using namespace neptun::f12::display;
static Snapshot feed(TimeScope& e,const Context& c,uint64_t first,const std::vector<uint16_t>& v){
    Snapshot s;assert(e.begin(c,first,unsigned(v.size())));for(auto a:v)assert(e.push(a));assert(e.finish(s));return s;
}
static bool blank(const TimingView& v){return !v.width_available&&!v.repetition_available&&!v.width_ns&&!v.period_ns&&!v.rate_millihz;}
int main(){
    const Context c{1,4000000,100,300,10};
    TimeScope e; unsigned cases=0;
    assert(blank(timing(nullptr)));++cases;
    // Synthetic rectangular laboratory envelopes, exact independent oracle.
    for(unsigned p=4;p<=256;++p){for(unsigned w=1;w<p-1;++w){
        std::vector<uint16_t> v(4*p+1,40);
        for(unsigned j=0;j<4;++j)for(unsigned k=1;k<=w;++k)v[j*p+k]=640;
        e.gap();auto s=feed(e,c,0,v);auto d=timing(&s);
        assert(d.width_available&&d.repetition_available&&d.width_ns==uint64_t(w)*250&&d.period_ns==uint64_t(p)*250);
        assert(d.rate_millihz==uint32_t(std::llround(4000000000.0L/p)));++cases;
    }}
    e.gap();auto s=feed(e,c,0,{40,640,640,40});auto d=timing(&s);
    assert(d.width_available&&d.width_ns==500&&!d.repetition_available&&!d.period_ns&&!d.rate_millihz);++cases;
    e.gap();s=feed(e,c,0,{40,640,40,40,640,40,40,40,40,40,640,40});d=timing(&s);
    assert(d.width_available&&!d.repetition_available);++cases;
    e.gap();s=feed(e,c,0,{40,640,640});assert(blank(timing(&s)));++cases;
    e.gap();s=feed(e,c,8,{640,40});assert(blank(timing(&s)));++cases;
    // A real transport-only geometry: validated finite Features with timing disabled.
    const Context finite{3,4000000,0,max_envelope,0};
    for(unsigned n:{398u,2034u}){
        e.gap();s=feed(e,finite,0,std::vector<uint16_t>(n,640));
        Features f{};f.scope=s;f.sequence=3;f.components={409600,0};
        ipc::Payload p;assert(ipc::encode(f,p));Features decoded{};assert(ipc::decode(p,3,finite,decoded));
        assert(blank(timing(&decoded.scope)));++cases;
    }
    // Fractional means, 64-bit bounds, saturation and incompatible clock.
    e.gap();s=feed(e,c,0,{40,640,40,40,40,640,640,40,40,40,640,40});
    s.timing={4,10,5,5,3,2,false};d=timing(&s);
    assert(d.width_ns==333&&d.period_ns==1250&&d.rate_millihz==800000000);++cases;
    s.timing={uint64_t(UINT32_MAX)*65535u,uint64_t(UINT32_MAX)*65534u,UINT32_MAX,UINT32_MAX,65535,65534,false};
    d=timing(&s);assert(d.width_available&&d.repetition_available&&d.width_ns==uint64_t(UINT32_MAX)*250u&&d.period_ns==d.width_ns&&d.rate_millihz==1);++cases;
    s.timing.saturated=true;assert(blank(timing(&s)));++cases;
    s.timing.saturated=false;s.context.fs=2000000;assert(blank(timing(&s)));++cases;
    s.context=c;s.timing.width_sum=UINT64_MAX;assert(blank(timing(&s)));++cases;
    std::printf("F12_DISPLAY_TIMING_PASS cases=%u view_host=%zu (no target GUI or RF)\n",cases,sizeof(TimingView));
}
