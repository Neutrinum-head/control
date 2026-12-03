// SPDX-License-Identifier: GPL-2.0-or-later
#include "measurement_core.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_measure_core;
static Complex in[max_fft],work[max_fft];
static float power[max_fft];
static void tone(unsigned n,double bin,double amp){
    for(unsigned i=0;i<n;++i){
        const double a=2*pi*bin*i/n;
        in[i]=Complex(float(amp*std::cos(a)),float(amp*std::sin(a)));
    }
}
int main(){
    unsigned checks=0;
    for(unsigned n=256;n<=2048;n*=2){
        for(unsigned w=0;w<3;++w){
            const auto window=static_cast<Window>(w);
            WindowInfo info{};
            assert(window_info(n,20000000,window,info));
            const double ratio=info.enbw_hz*n/20000000.0;
            const double expected=w==0?1.0:w==1?1.5:3.770246;
            assert(std::abs(ratio-expected)<0.0001);++checks;
            for(int k=-71;k<=71;k+=17){
                tone(n,k,0.25);
                assert(measure(in,work,power,n,20000000,window));
                Peak p{};
                assert(peak(power,n,20000000,99000000,window,p));
                assert(p.bin==unsigned(int(n/2)+k));
                assert(std::abs(p.hz-bin_hz(99000000,20000000,n,p.bin))<20);
                assert(std::abs(p.dbfs-20*std::log10(0.25))<0.002);++checks;
                tone(n,k,0.025);
                assert(measure(in,work,power,n,20000000,window));
                Peak q{};
                assert(peak(power,n,20000000,99000000,window,q));
                assert(std::abs(q.dbfs-p.dbfs+20)<0.002);++checks;
            }
            for(int fraction=0;fraction<=10;++fraction){
                const double k=12+fraction*0.05;
                tone(n,k,0.25);
                assert(measure(in,work,power,n,20000000,window));
                Peak p{};
                assert(peak(power,n,20000000,7090000000LL,window,p));
                if(window==Window::FlatTop)assert(std::abs(p.dbfs-20*std::log10(0.25))<0.02);
                if(window==Window::Hann)assert(std::abs(p.hz-(7090000000.0+k*20000000.0/n))<0.018*20000000.0/n);
                ++checks;
            }
        }
    }
    for(unsigned i=0;i<256;++i)power[i]=0;
    Peak p{};assert(!peak(power,256,20000000,0,Window::Rect,p));++checks;
    power[0]=-1;assert(!peak(power,256,20000000,0,Window::Rect,p));++checks;
    Settings s{20000000,256,Window::Rect,16,16,0};
    CalibrationPoint cal[2]{{90000000,-19,-52,-30},{110000000,-17,-50,-32}};
    double dbm=0;
    assert(calibrated_dbm(s,s,cal,2,100000000,-40,dbm)&&std::abs(dbm+58)<1e-9);++checks;
    assert(!calibrated_dbm(s,s,cal,2,89000000,-40,dbm));++checks;
    assert(!calibrated_dbm(s,s,cal,2,100000000,-51,dbm));++checks;
    auto altered=s;altered.lna=24;
    assert(!calibrated_dbm(altered,s,cal,2,100000000,-40,dbm));++checks;
    for(const Range r: {Range{0,7100000000LL,12000000},Range{89000000,109000000,12000000},
                       Range{7089000000LL,7100000000LL,10000000},Range{1,2,1000000}}){
        int64_t previous=r.low;
        const auto n=segment_count(r);
        assert(n);
        for(uint64_t i=0;i<n;++i){
            Segment seg{};assert(segment(r,i,seg)&&seg.low==previous);
            assert(seg.high-seg.low<=r.usable_hz&&seg.center>=seg.low&&seg.center<seg.high);
            assert(covers(seg,seg.low,seg.high)&&!covers(seg,seg.low+1,seg.high));
            previous=seg.high;++checks;
        }
        assert(previous==r.high);
        Segment seg{};assert(!segment(r,n,seg));++checks;
    }
    assert(segment_count({0,1,0})==0);++checks;
    std::printf("F7 NUMERICAL CORE HOST PASS: %u checks\n",checks);
}
