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
    std::puts("A08_BAND_MOMENTS_HOST_PASS");
}
