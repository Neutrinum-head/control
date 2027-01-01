// SPDX-License-Identifier: GPL-2.0-or-later
#include "p02_protocol.hpp"
#include <cassert>
#include <cstdio>
using namespace hunter_pro::p02;
int main(){
    Config c{};c.frame={97000000,fs_hz,1,1024,1025};c.threshold_db=12;c.auto_learn=0;
    Measurement m;assert(m.configure(c));
    std::array<float,fft_n> p{};p.fill(1e-8f);
    for(unsigned j=0;j<3;++j){assert(m.configure(c));assert(m.process(p,j).state==State::learning);}
    p[1024]=1e-2f;
    for(unsigned j=3;j<8;++j)assert(m.process(p,j).event_count==1);
    c.gain_epoch++;assert(m.configure(c));assert(m.process(p,8).state==State::learning);
    c.baseline_mode=2;c.baseline_floor=1e-8f;assert(m.configure(c));assert(m.process(p,9).event_count==1);
    assert(hunter_pro::rf_positive_khz(97018766)==97018);
    assert(hunter_pro::rf_positive_khz(7099999999LL)==7099999);
    puts("PASS local narrow temporal floor, independent baseline, gain epoch and RF bounds");
}
