// SPDX-License-Identifier: GPL-2.0-or-later
// R716 regression: ZERO completion is based on qualified measurements, not total run time.
#include "scale_calibration.hpp"
#include "band_plan.hpp"
#include <array>
#include <cassert>
#include <cstdio>
namespace sc=neptun_indicator::scale_calibration;
namespace bp=neptun_indicator::band_plan;
namespace pv=neptun_indicator::presentation;
using Run=sc::ZeroRun<6>;
struct Range{uint64_t lo,hi;};
static unsigned complete(const std::array<Range,6>& ranges,bp::Config rf,bool broad) {
    Run zero;
    zero.start();
    std::array<uint64_t,6> cursor{};
    std::array<unsigned,6> wrapped{};
    unsigned elapsed=0,visits=0,j=0;
    static_assert(sizeof(sc::ZeroChannel)==14&&sc::ZeroChannel::required==11,"six bounded streaming ranks");
    while(zero.state==Run::Collect){
        const auto slice=bp::slice(ranges[j].lo,ranges[j].hi,cursor[j],rf);
        assert(slice.start<slice.stop);
        cursor[j]=bp::advance(slice,ranges[j].hi);
        const bool wrap=!cursor[j];
        if(wrap)++wrapped[j];
        pv::Row row{};row.flags=pv::Fresh;
        row.primary=int16_t(-900+int(j)*50+int(visits%7));
        row.secondary=int16_t(-750+int(j)*30+int(visits%5));
        elapsed+=50;
        ++visits;
        // Each progress interval is bounded; a long healthy run must finish.
        zero.capture(j,row,wrap,false);
        if(zero.state==Run::Collect){do {j=(j+1)%6;} while(!(zero.remaining&(1u<<j)));}
        assert(visits<100000);
    }
    assert(zero.state==Run::Ready&&zero.remaining==0);
    for(unsigned i=0;i<6;++i) {
        assert(zero.channels[i].ready()&&wrapped[i]==11);
        neptun_indicator::Scale scale{-90,1.5,0.5,60};
        // The result is independent of the previously adjusted LO when HI is held fixed.
        assert(sc::zero_two(scale,zero.channels[i].avg));
        assert(std::abs((0.1*zero.channels[i].avg-scale.low)/scale.step-2)<1e-9);
    }
    if(broad)assert(elapsed>20000);
    assert(zero.stop()==Run::Ready);
    return visits;
}
int main(){
    const std::array<Range,6> reported{{{100000000,200000000},{200000000,300000000},{300000000,400000000},{500000000,800000000},{800000000,3000000000ULL},{10000000,11000000}}};
    auto short_profile=reported;short_profile[4].hi=900000000;
    auto maximal=reported;maximal[4]={100000,7000000000ULL};
    const unsigned wide=complete(reported,{0,0,0},true);
    const unsigned short_count=complete(short_profile,{0,0,0},false);
    const unsigned full=complete(maximal,{0,0,0},true);
    assert(wide>short_count&&full>wide);
    for(unsigned j=0;j<6;++j){
        for(unsigned reason=0;reason<3;++reason){
            Run z;z.start();
            pv::Row row{};row.flags=pv::Fresh;row.primary=-900;row.secondary=-800;
            assert(z.capture(j,row,false,false));
            if(reason==0){row.flags=0;assert(!z.capture(j,row,true,false));}
            if(reason==1){row.secondary=pv::unavailable;assert(!z.capture(j,row,true,false));}
            if(reason==2){z.retry(j,true);}
            assert(z.state==Run::Retry&&z.failed_channel()==j&&z.timed_out()==(reason==2));
            assert(z.stop()==Run::Retry);
            z.start();assert(z.remaining==63&&z.state==Run::Collect);
        }
    }
    std::printf("ZERO UNIVERSAL PASS wide=%u short=%u full=%u failures=18\n",wide,short_count,full);
}
