// SPDX-License-Identifier: GPL-2.0-or-later
#include "band_moments.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_indicator;
int main(){
    band_moments::Workspace ws{};bounded::Block b{};
    // Exact periodic centered DC and quarter-rate complex tone: no spectral leakage.
    auto in=[](unsigned i){const int x=int(i%4);return IQ8{int8_t(20+(x==0?40:x==2?-40:0)),int8_t(x==1?40:x==3?-40:0)};};
    assert(band_moments::measure(ws,in,2000000,b));
    assert(b.sum_power==400u*band_moments::n);
    assert(band_moments::measure(ws,in,10000000,b));
    assert(b.sum_power>=1995u*band_moments::n&&b.sum_power<=2005u*band_moments::n);
    assert(!band_moments::measure(ws,in,20000000,b)&&!band_moments::measure(ws,in,100,b));
    assert(!band_moments::measure(ws,[](unsigned){return IQ8{127,0};},1000000,b));
    uint32_t rails=0;
    assert(!band_moments::measure(ws,[](unsigned i){return IQ8{int8_t(i==0?127:0),int8_t(i==2?-128:0)};},200000,b,0,&rails)&&rails==2);
    for(int sign=-1;sign<=1;sign+=2){
        auto mixed=[sign](unsigned i){
            const double phase=sign*2.0*3.14159265358979323846*(i%8)/8.0;
            return IQ8{int8_t(25+std::lround(30*std::cos(phase))),int8_t(std::lround(30*std::sin(phase)))};
        };
        assert(band_moments::measure(ws,mixed,200000,b,sign*256,&rails)&&rails==0);
        assert(b.sum_power>=870u*band_moments::n&&b.sum_power<=930u*band_moments::n);
        assert(band_moments::measure(ws,[](unsigned){return IQ8{25,0};},200000,b,sign*256,&rails));
        assert(b.sum_power==0);
    }
    assert(band_plan::tune(99900000,100100000)==100000000);
    const band_plan::Config offset{0,2,0};
    assert(band_plan::tune(99900000,100100000,offset)==97500000);
    assert(band_plan::shift(99900000,100100000,offset)==256);
    assert(band_plan::tune(100000,300000,offset)==2700000);
    assert(band_plan::shift(100000,300000,offset)==-256);
    assert(band_plan::shift(95000000,105000000,offset)==0);
    for(uint8_t r=0;r<3;++r){
        band_plan::Config c{r,2,3};const auto rate=band_plan::sample_rate(c);
        assert(band_plan::supported(200000,c)&&band_plan::blocks(c)==8);
        assert(!band_plan::supported(rate/5+1,c));
        assert(band_plan::tune(99900000,100100000,c)==100000000-rate/8);
        rf_diag::Stats d{};
        auto tone=[](unsigned i){const double p=2*3.14159265358979323846*(i%8)/8;
          return IQ8{int8_t(20+std::lround(20*std::cos(p))),int8_t(std::lround(20*std::sin(p)))};};
        assert(band_moments::measure(ws,tone,200000,b,256,&rails,rate,&d));
        assert(rf_diag::valid(d)&&d.sum_i==40960&&d.sum_q==0&&d.rails==0&&d.rate==rate);
        assert(b.sum_power>=380u*2048&&b.sum_power<=420u*2048);
    }
    assert(!band_plan::valid({3,0,0})&&!band_plan::valid({0,3,0})&&!band_plan::valid({0,0,4}));
    std::puts("A08_BAND_MOMENTS_HOST_PASS");
}
