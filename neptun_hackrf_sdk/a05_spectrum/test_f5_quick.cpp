// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <iostream>
#include "channel_config.hpp"
#include "../neptun_core/frequency_range.hpp"
#include "spectrum_controls.hpp"
int main(){
    using namespace neptun_a05;
    neptun_config::Channel c;Markers m;
    c.start_khz=90000;c.stop_khz=110001;c.step_khz=1;
    const auto cf=neptun_config::center(c);
    assert(adjust_quick(c,m,15,1)&&neptun_config::center(c)==cf);
    assert(c.start_khz==89999&&c.stop_khz==110002);
    const auto span=c.stop_khz-c.start_khz;
    assert(adjust_quick(c,m,8,7)&&c.stop_khz-c.start_khz==span&&neptun_config::center(c)==cf+7000);
    auto prior=c;
    assert(apply_quick_number(c,m,0,7100000000LL)==NumberResult::Invalid);
    assert(neptun_config::same_settings(c,prior));
    assert(apply_quick_number(c,m,15,20000000)==NumberResult::Grid);
    assert(neptun_config::same_settings(c,prior));
    assert(apply_quick_number(c,m,9,100000)==NumberResult::Ok&&c.step_khz==100);
    assert(apply_quick_number(c,m,9,200000)==NumberResult::Invalid&&c.step_khz==100);
    assert(apply_quick_number(c,m,2,24000000)==NumberResult::Ok&&c.lna==24);
    assert(apply_quick_number(c,m,2,25000000)==NumberResult::Invalid&&c.lna==24);
    assert(apply_quick_number(c,m,3,63000000)==NumberResult::Invalid);
    assert(apply_quick_number(c,m,7,60000000)==NumberResult::Ok&&c.depth==60);
    assert(apply_quick_number(c,m,17,123456789)==NumberResult::Invalid);
    assert(apply_quick_number(c,m,17,103456789)==NumberResult::Ok&&m.a_hz==103456789);
    assert(adjust_quick(c,m,17,2)&&m.a_hz==103656789);
    assert(apply_quick_number(c,m,17,int64_t(c.stop_khz)*1000)==NumberResult::Invalid);
    assert(apply_quick_number(c,m,4,0)==NumberResult::Invalid);
    c.start_khz=0;c.stop_khz=10;c.step_khz=1000;
    assert(adjust_quick(c,m,0,1)&&c.start_khz==0&&c.stop_khz==10);
    assert(adjust_quick(c,m,8,-3)&&c.start_khz==0&&c.stop_khz==10);
    assert(marker_in_range(c,m.a_hz)&&marker_in_range(c,m.b_hz));
    c.start_khz=246000;c.stop_khz=296000;
    keep_markers_visible(c,m);
    assert(marker_in_range(c,m.a_hz)&&marker_in_range(c,m.b_hz)&&m.a_hz<m.b_hz);
    const auto a=m.a_hz,b=m.b_hz;keep_markers_visible(c,m);assert(m.a_hz==a&&m.b_hz==b);
    assert(apply_quick_number(c,m,8,6100000000LL)==NumberResult::Ok);
    assert(marker_in_range(c,m.a_hz)&&marker_in_range(c,m.b_hz));
    c.start_khz=7099999;c.stop_khz=7100000;
    keep_markers_visible(c,m);assert(marker_in_range(c,m.a_hz)&&marker_in_range(c,m.b_hz)&&m.a_hz<m.b_hz);
    std::cout<<"F5F5_MARKER_RANGE_HOST_PASS\n";
}
