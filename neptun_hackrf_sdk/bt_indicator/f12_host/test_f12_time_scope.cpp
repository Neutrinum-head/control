#include "f12_time_scope.hpp"
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>
#include <algorithm>
using namespace neptun::f12;
static Snapshot feed(TimeScope& e, Context c, uint64_t start, const std::vector<uint16_t>& v){
    Snapshot s;assert(e.begin(c,start,unsigned(v.size())));for(auto a:v)assert(e.push(a));assert(e.finish(s));return s;
}
int main(){
    const Context c{1,4000000,100,300,10};
    TimeScope e;Snapshot s;
    // Complete pulses: 20 samples wide, 100 samples period. Split inside pulses.
    std::vector<uint16_t> v(501,40);
    for(unsigned j=0;j<5;++j)for(unsigned k=10;k<30;++k)v[j*100+k]=640;
    unsigned pos=0;
    for(unsigned n:{17u,83u,124u,127u,150u}){s=feed(e,c,pos,{v.begin()+pos,v.begin()+pos+n});pos+=n;}
    assert(pos==v.size()&&s.timing.widths==5&&s.timing.width_sum==100);
    assert(s.timing.periods==4&&s.timing.period_sum==400&&s.timing.period_valid(10));
    assert(s.timing.period_min==100&&s.timing.period_max==100);
    // Gap and context change cannot invent a width or a period.
    s=feed(e,c,700,{640,640,40,640,40});assert(s.timing.widths==1&&s.timing.periods==0);
    Context c2=c;c2.epoch=2;s=feed(e,c2,705,{640,40,640,40});assert(s.timing.widths==1&&!s.timing.periods);
    e.gap();s=feed(e,c,0,{40,640,640});assert(!s.timing.widths);
    e.gap();s=feed(e,c,3,{640,40});assert(!s.timing.widths);
    // Insufficient/irregular periods, invalid thresholds, incomplete block,
    // overflow, failed sample, and unchanged destination on failed finish.
    e.gap();s=feed(e,c,0,{40,640,40,40,640,40,40,40,40,40,640,40});
    assert(s.timing.periods==2&&!s.timing.period_valid(10));
    assert(!e.begin(c,UINT64_MAX,1));assert(!e.begin(c,0,0));
    Context bad=c;bad.low=bad.high;assert(!e.begin(bad,0,2));
    assert(e.begin(c,0,2));assert(e.push(40));Snapshot keep=s;assert(!e.finish(s));assert(s.first==keep.first&&s.count==keep.count);
    assert(e.begin(c,0,2));assert(!e.push(max_envelope+1));assert(!e.finish(s));
    assert(e.begin(c,0,1));assert(!e.begin(c,1,1));assert(!e.finish(s));
    // All supported block geometries: exact bucket endpoints and a narrow peak.
    std::mt19937 rng(12345);uint64_t bins=0;
    for(unsigned n=1;n<=max_block;++n){
        std::vector<uint16_t> a(n);for(auto& x:a)x=uint16_t(rng()%(max_envelope+1));
        e.gap();s=feed(e,c,0,a);assert(s.count==n&&s.bins==std::min(n,scope_bins));
        for(unsigned j=0;j<s.bins;++j){auto lo=a.begin()+j*n/s.bins,hi=a.begin()+(j+1)*n/s.bins;
            auto mm=std::minmax_element(lo,hi);assert(s.trace[j].lo==*mm.first&&s.trace[j].hi==*mm.second);++bins;}
    }
    // Differential test: the same contiguous envelope under independent random partitioning.
    unsigned partitions=0;
    for(unsigned trial=0;trial<256;++trial){
        std::vector<uint16_t> a(2048,40);unsigned k=1;
        while(k<a.size()) {const unsigned w=1+rng()%40;for(unsigned j=0;j<w&&k+j<a.size();++j)a[k+j]=640;k+=w+1+rng()%40;}
        e.gap();const auto reference=feed(e,c,0,a).timing;e.gap();unsigned at=0;
        while(at<a.size()){const unsigned n=std::min<unsigned>(1+rng()%97,a.size()-at);s=feed(e,c,at,{a.begin()+at,a.begin()+at+n});at+=n;++partitions;}
        assert(s.timing.widths==reference.widths&&s.timing.periods==reference.periods&&s.timing.width_sum==reference.width_sum&&s.timing.period_sum==reference.period_sum&&s.timing.period_min==reference.period_min&&s.timing.period_max==reference.period_max);
    }
    // Count exhaustion invalidates statistics instead of wrapping or claiming fresh measurements.
    e.gap();std::vector<uint16_t> many(2048);for(unsigned i=0;i<many.size();++i)many[i]=i%2?640:40;
    for(unsigned j=0;j<65;++j)s=feed(e,c,uint64_t(j)*many.size(),many);
    assert(s.timing.saturated&&!s.timing.width_valid()&&!s.timing.period_valid(10));
    // Exact moment projection; reference sums use independent sample loop.
    Components m;assert(project_moments(32,32*320,32*320u*320u,m));assert(m.dc_q8==102400&&m.ac_q8==0);
    assert(project_moments(32,16*640,16*640u*640u,m));assert(m.dc_q8==102400&&m.ac_q8==102400);
    assert(!project_moments(0,0,0,m));assert(!project_moments(32,640,0,m));
    assert(!project_moments(32,1,100,m));assert(!project_moments(32,1,0,m));
    unsigned moment_cases=0;
    for(unsigned n=1;n<=max_block;++n){uint32_t a=0;uint64_t a2=0;long double x=0,y=0;
        for(unsigned k=0;k<n;++k){unsigned z=rng()%(max_envelope+1);a+=z;a2+=uint64_t(z)*z;x+=z;y+=static_cast<long double>(z)*z;}
        assert(project_moments(n,a,a2,m));long double dc=(x/n)*(x/n),ac=y/n-dc;
        // long-double reference; tie cases allow 1 unit for independent rounding.
        assert(std::abs(static_cast<long double>(m.dc_q8)-dc)<=0.5000001L);
        assert(std::abs(static_cast<long double>(m.ac_q8)-ac)<=0.5000001L);++moment_cases;
    }
    std::printf("F12_TIME_SCOPE_HOST_PASS bins=%llu moment_cases=%u partitions=%u snapshot=%zu state=%zu\n",(unsigned long long)bins,moment_cases,partitions,sizeof(Snapshot),sizeof(TimeScope));
}
