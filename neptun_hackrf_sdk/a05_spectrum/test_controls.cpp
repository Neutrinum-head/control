// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <iostream>
#include "channel_config.hpp"
#include "../neptun_core/frequency_range.hpp"
#include "spectrum_controls.hpp"
#include "keypad_entry.hpp"
int main(){
    using neptun_a05::NumberResult;
    neptun_config::Channel c;uint32_t ref=99000;neptun_a05::Markers m{};
    const auto edit=[&](unsigned f,int64_t v){return neptun_a05::apply_number(c,ref,m,f,v);};
    assert(edit(8,1234569000)==NumberResult::Ok);
    assert(c.start_khz==1224569&&c.stop_khz==1244569);
    assert(edit(15,50000000)==NumberResult::Ok&&c.stop_khz-c.start_khz==50000);
    const auto prior=c;
    assert(edit(8,1234569100)==NumberResult::Grid);
    assert(edit(15,1000)==NumberResult::Grid);
    assert(neptun_config::same_settings(c,prior));
    assert(edit(0,20000000)==NumberResult::Ok&&edit(1,500000000)==NumberResult::Ok);
    assert(neptun_config::valid_request(c));
    assert(edit(0,7100000000LL)==NumberResult::Ok&&!neptun_config::valid_request(c));
    assert(edit(8,100000000)==NumberResult::Invalid);
    assert(edit(0,20000000)==NumberResult::Ok);
    assert(edit(1,7100000000LL)==NumberResult::Ok&&neptun_config::valid_request(c));
    assert(edit(1,7100000001LL)==NumberResult::Invalid);
    assert(edit(12,100000100)==NumberResult::Grid&&ref==99000);
    assert(edit(12,100001000)==NumberResult::Ok&&ref==100001);
    assert(edit(17,1234569100)==NumberResult::Ok&&m.a_hz==1234569100);
    assert(edit(18,-1)==NumberResult::Invalid&&m.b_hz==100000000);
    auto imported=c;
    assert(neptun_a05::apply_profile_range(imported,20000000,500000000)==NumberResult::Ok);
    assert(imported.start_khz==20000&&imported.stop_khz==500000);
    assert(imported.lna==c.lna&&imported.vga==c.vga&&imported.average==c.average&&imported.step_khz==c.step_khz);
    const auto imported_prior=imported;
    assert(neptun_a05::apply_profile_range(imported,20000001,500000000)==NumberResult::Grid);
    assert(neptun_a05::apply_profile_range(imported,21000000,500000001)==NumberResult::Grid);
    assert(neptun_a05::apply_profile_range(imported,500000000,20000000)==NumberResult::Invalid);
    assert(neptun_a05::apply_profile_range(imported,20000000,7100000001ULL)==NumberResult::Invalid);
    assert(neptun_config::same_settings(imported,imported_prior));
    assert(neptun_a05::apply_profile_range(imported,0,7100000000ULL)==NumberResult::Ok);
    assert(imported.start_khz==0&&imported.stop_khz==7100000);
    neptun_a05::KeypadEntry e;
    for(unsigned k:{0u,1u,2u,3u,9u,4u,5u,8u})e.key(k);
    assert(e.hz()==1234569000LL);e.key(13);assert(e.action==1);
    e.reset();e.key(9);e.key(10);e.key(10);e.key(10);e.key(10);e.key(10);e.key(0);
    assert(e.hz()==1);e.key(1);assert(e.error&&e.hz()==-1);e.key(13);assert(e.action==0);
    e.key(12);assert(e.length==0&&!e.error);e.key(14);assert(e.action==2);
    e.reset();e.key(9);e.key(13);assert(e.error&&!e.action);
    e.reset();e.key(0);e.key(9);e.key(9);assert(e.error);e.key(11);assert(e.hz()==1000000);
    e.reset();for(unsigned k=0;k<4;++k)e.key(8);e.key(8);assert(e.error);
    std::cout<<"A05_CONTROLS_HOST_PASS exact adapter/markers/draft\n";
}
