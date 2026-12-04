// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <iostream>
#include "channel_config.hpp"
#include "../neptun_core/frequency_range.hpp"
#include "../a04_f7_target/calibration.hpp"
#include "spectrum_controls.hpp"
#include "settings_codec.hpp"
#include "setup_controls.hpp"
int main(){
 using namespace neptun_a05;
 neptun_config::Channel c; Markers m;neptun_cal::Reference r;
 c.start_khz=200000;c.stop_khz=300000;c.step_khz=1000;
 assert(adjust_quick(c,m,15,1)&&c.start_khz==199500&&c.stop_khz==300500);
 assert(adjust_quick(c,m,15,-1)&&c.start_khz==200000&&c.stop_khz==300000);
 c.step_khz=1; auto w=c.stop_khz-c.start_khz;
 assert(adjust_quick(c,m,15,1)&&c.stop_khz-c.start_khz==w+1);
 assert(adjust_quick(c,m,15,-1)&&c.stop_khz-c.start_khz==w);
 c.fft_shift=3;c.average=8;assert(neptun_config::valid_request(c));
 for(unsigned id:{16u,20u,21u,22u,23u}){auto old=m.mode;assert(edit_setup_value(c,r,m,id,0,true,-1)&&m.mode==(old^marker_bit(id)));}
 assert(apply_quick_number(c,m,19,22000000)==NumberResult::Ok);
 assert(apply_quick_number(c,m,24,53000000)==NumberResult::Ok);
 assert(m.level==-22&&m.level2==-53);
 SettingsRecord a;assert(encode_settings(a,1,c,r,m));
 Markers n;neptun_config::Channel next;neptun_cal::Reference q;
 assert(decode_settings(a,next,q,n)&&n.level==m.level&&n.level2==m.level2&&n.mode==m.mode);
 a.bytes[3]='1';a.bytes[27]=2;a.bytes[31]=0;put32(a.bytes+52,settings_checksum(a));
 assert(decode_settings(a,next,q,n)&&n.mode==6&&n.level2==-60);
 std::cout<<"F6_CONTROLS_HOST_PASS\n";
}
