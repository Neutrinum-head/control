// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <iostream>
#include "channel_config.hpp"
#include "../neptun_core/frequency_range.hpp"
#include "calibration.hpp"
#include "spectrum_controls.hpp"
#include "settings_codec.hpp"
#include "setup_controls.hpp"
int main(){
    using namespace neptun_a05;
    neptun_config::Channel c;neptun_cal::Reference r;Markers m;
    assert(setup_count==10);
    assert(edit_setup_value(c,r,m,6,0,false,4000000)&&c.average==4);
    assert(!edit_setup_value(c,r,m,6,0,false,3000000)&&c.average==4);
    assert(edit_setup_value(c,r,m,10,0,false,2048000000)&&c.fft_shift==3&&c.average==1);
    assert(!edit_setup_value(c,r,m,10,0,false,300000000));
    assert(edit_setup_value(c,r,m,13,0,false,30000000)&&r.input_dbm==-30);
    assert(!edit_setup_value(c,r,m,13,0,false,121000000)&&r.input_dbm==-30);
    assert(edit_setup_value(c,r,m,19,0,false,80000000)&&m.level==-80);
    assert(!edit_setup_value(c,r,m,19,0,false,81000000));
    assert(edit_setup_value(c,r,m,12,0,false,100000000)&&r.khz==100000);
    assert(!edit_setup_value(c,r,m,12,0,false,100000001)&&r.khz==100000);
    assert(setup_value(c,r,m,12)==100000000&&setup_value(c,r,m,13)==30000000);
    assert(edit_setup_value(c,r,m,11,1,false,-1)&&r.enabled);
    assert(!edit_setup_value(c,r,m,12,0,false,500000000)&&r.khz==100000);
    assert(!edit_setup_value(c,r,m,14,1,true,-1));
    assert(!edit_setup_value(c,r,m,20,1,false,-1));
    std::cout<<"F5_F3_IMMEDIATE_SET_HOST_PASS\n";
}
