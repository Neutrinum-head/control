// SPDX-License-Identifier: GPL-2.0-or-later
#include "practical_cal.hpp"
#include <cassert>
#include <cstdio>
namespace p=neptun_indicator::practical_cal;
int main(){
    const p::Cell measured{-128,-589};
    // Actual #711 direct raw readings; offset here is nominal, uncorrected.
    assert(p::nominal_dbm(measured,-472)==-600);
    assert(p::nominal_dbm(measured,-372)==-500);
    assert(p::receiver_excess(measured,-472)==117);
    assert(p::equivalent_noise_dbm(measured)==-717);
    const p::Cell noise{p::unavailable,-600},gain{-128,p::unavailable};
    assert(p::receiver_excess(noise,-500)==100);
    assert(p::nominal_dbm(noise,-500)==p::unavailable);
    assert(p::nominal_dbm(gain,-500)==-628);
    assert(p::receiver_excess(gain,-500)==p::unavailable);
    assert(p::nominal_dbm({32767,0},32767)==p::unavailable);
    assert(p::nominal_dbm({-32767,0},-1)==p::unavailable);
    assert(p::receiver_excess({0,32767},-32767)==p::unavailable);
    for(int32_t x=-32767;x<=32767;++x){
        const auto y=p::nominal_dbm(measured,int16_t(x));
        assert(y==(x-128<=INT16_MIN?p::unavailable:x-128));
    }
    std::puts("RFCAL_PRACTICAL_CAL_HOST_PASS");
}
