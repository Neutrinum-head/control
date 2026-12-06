// SPDX-License-Identifier: GPL-2.0-or-later
#include "band_moments.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_indicator;
namespace d=band_moments;
static double mean(const bounded::Block& b){return double(b.sum_power)/b.count;}
int main(){
    double worst=0;
    for(unsigned i=0;i<=65536;++i){
        const float x=0.7853981633974483f*float(i)/65536.0f;
        const double ref=std::tan(double(x));
        const double got=d::prewarp(x);
        assert(std::isfinite(got)&&got>=0);
        if(i)worst=std::max(worst,std::abs(got-ref)/ref);
        else assert(got==0);
    }
    assert(worst<5e-7);
    std::printf("A08_PREWARP_REFERENCE_PASS max_relative=%.9g\n",worst);
    d::Workspace ws{};bounded::Block b{};
    static_assert(sizeof(ws)==56,"no FFT workspace");
    const auto cw=[](unsigned){return IQ8{40,0};};
    const auto pulse=[](unsigned i){return IQ8{int8_t(i>=900&&i<1100?80:0),0};};
    for(uint8_t r=0;r<3;++r){
        band_plan::Config c{r,0,0};const auto rate=band_plan::sample_rate(c);
        const auto width=rate/100;
        uint32_t rails=0;
        rf_diag::Stats diag{};
        assert(d::measure(ws,cw,width,b,0,&rails,rate,&diag));
        assert(b.count==2048-d::warmup(width,rate)&&rails==0);
        assert(mean(b)>1590&&mean(b)<1610&&b.peak_power<1620);
        assert(diag.sum_i==81920&&diag.sum_q==0&&diag.sum_power==3276800);
        auto tone=[rate](unsigned i,uint32_t hz){
            const double phase=6.2831853071795864769*double(i)*hz/rate;
            return IQ8{int8_t(std::lround(60*std::cos(phase))),int8_t(std::lround(60*std::sin(phase)))};
        };
        assert(d::measure(ws,[&](unsigned i){return tone(i,width/2);},width,b,0,&rails,rate));
        assert(mean(b)>1700&&mean(b)<1900);
        assert(d::measure(ws,[&](unsigned i){return tone(i,width*2);},width,b,0,&rails,rate));
        assert(mean(b)<5);
        for(int sign=-1;sign<=1;sign+=2){
            const auto mixed=[sign](unsigned i){
                const double p=sign*6.2831853071795864769*(i%8)/8;
                return IQ8{int8_t(25+std::lround(30*std::cos(p))),int8_t(std::lround(30*std::sin(p)))};
            };
            assert(d::measure(ws,mixed,width,b,sign*256,&rails,rate));
            assert(mean(b)>870&&mean(b)<930);
            assert(d::measure(ws,[](unsigned){return IQ8{25,0};},width,b,sign*256,&rails,rate));
            assert(mean(b)<1);
        }
        assert(d::measure(ws,pulse,width,b,0,&rails,rate));
        assert(b.peak_power>4000&&mean(b)<2000);
        assert(!d::measure(ws,cw,rate/2048,b,0,&rails,rate));
        assert(!d::measure(ws,cw,rate,b,0,&rails,rate));
        assert(!d::measure(ws,[](unsigned i){return IQ8{int8_t(i==2?127:0),0};},width,b,0,&rails,rate)&&rails==1);
        std::printf("DIRECT_RATE_%u pulse_width_us=%.1f warmup=%u valid=%u\n",rate,200e6/rate,d::warmup(width,rate),2048-d::warmup(width,rate));
    }
    assert(band_plan::tune(99900000,100100000)==100000000);
    const band_plan::Config offset{0,2,0};
    assert(band_plan::tune(99900000,100100000,offset)==97500000);
    assert(band_plan::shift(99900000,100100000,offset)==256);
    assert(band_plan::tune(100000,300000,offset)==2700000);
    assert(band_plan::shift(100000,300000,offset)==-256);
    assert(!band_plan::supported(10000,{}));
    assert(!band_plan::supported(4000001,offset));
    assert(!band_plan::valid({3,0,0})&&!band_plan::valid({0,3,0})&&!band_plan::valid({0,0,4}));
    namespace bp=band_plan;
    for(uint8_t rate=0;rate<3;++rate){
        for(uint8_t dc=0;dc<3;++dc){
            const bp::Config c{rate,dc,0};
            const uint64_t lo=2400000000ULL,hi=2480000000ULL;
            uint64_t cursor=0,prior=lo;
            unsigned tiles=0;
            do{
                auto tile=bp::slice(lo,hi,cursor,c);
                assert(tile.start==prior&&tile.stop<=hi&&tile.stop>tile.start);
                assert(bp::supported(tile.stop-tile.start,c));
                prior=tile.stop;cursor=bp::advance(tile,hi);++tiles;
                assert(tiles<=80);
            }while(cursor);
            assert(prior==hi&&tiles==(80000000+bp::max_width(c)-1)/bp::max_width(c));
            const auto a=bp::slice(0,7000000000ULL,0,c);
            assert(a.start==0&&a.stop==bp::max_width(c));
            const auto b=bp::slice(0,7000000000ULL,7000000000ULL-bp::max_width(c),c);
            assert(b.stop==7000000000ULL&&bp::advance(b,7000000000ULL)==0);
            const uint64_t end=lo+bp::max_width(c)+1;
            auto t=bp::slice(lo,end,0,c);
            assert(bp::supported(t.stop-t.start,c));
            auto u=bp::slice(lo,end,bp::advance(t,end),c);
            assert(u.start==t.stop&&u.stop==end&&bp::supported(u.stop-u.start,c));
        }
    }
    const auto narrow=bp::effective(1,{0,2,0});
    assert(narrow.rate==2&&bp::filter_width(1,narrow)==19532);
    assert(bp::supported(bp::filter_width(1,narrow),narrow));
    assert(bp::shift(2400000000ULL,2400000001ULL,narrow)==256);
    assert(bp::effective(50000,{0,0,0}).rate==1);
    std::puts("A08_LOGICAL_BAND_SLICES_PASS");
    std::puts("A08_BAND_MOMENTS_HOST_PASS");
}
