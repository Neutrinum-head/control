// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <iostream>
#include "channel_config.hpp"
#include "../neptun_core/frequency_range.hpp"
#include "calibration.hpp"
#include "spectrum_controls.hpp"
#include "settings_codec.hpp"
int main(){
    using namespace neptun_a05;
    neptun_config::Channel c;neptun_cal::Reference ref;Markers m;
    c.start_khz=20000;c.stop_khz=500000;c.step_khz=100;c.fft_shift=3;c.average=1;c.lna=40;c.vga=62;c.depth=40;
    m.a_hz=1;m.b_hz=7100000000LL;m.mode=2;m.level=-73;
    SettingsRecord r,next;
    assert(encode_settings(r,0xffffffffu,c,ref,m));
    assert(encode_settings(next,0,c,ref,m)&&same_payload(r,next));
    assert(newer_generation(0,0xffffffffu)&&!newer_generation(0xffffffffu,0)&&!newer_generation(7,7));
    neptun_config::Channel d;neptun_cal::Reference dr;Markers dm;
    assert(decode_settings(r,d,dr,dm));
    assert(neptun_config::same_settings(c,d)&&c.step_khz==d.step_khz&&neptun_cal::same(ref,dr));
    assert(dm.a_hz==m.a_hz&&dm.b_hz==m.b_hz&&dm.mode==m.mode&&dm.level==m.level);
    for(unsigned i=0;i<SettingsRecord::size;++i){
        auto bad=r;bad.bytes[i]^=1;assert(!decode_settings(bad,d,dr,dm));
        assert(neptun_config::same_settings(c,d)&&c.step_khz==d.step_khz&&dm.b_hz==m.b_hz);
    }
    auto bad=r;bad.bytes[20]=255;put32(bad.bytes+52,settings_checksum(bad));assert(!decode_settings(bad,d,dr,dm));
    bad=r;bad.bytes[29]=2;put32(bad.bytes+52,settings_checksum(bad));assert(!decode_settings(bad,d,dr,dm));
    bad=r;put64(bad.bytes+44,UINT64_MAX);put32(bad.bytes+52,settings_checksum(bad));assert(!decode_settings(bad,d,dr,dm));
    bad=r;bad.bytes[3]='2';put32(bad.bytes+52,settings_checksum(bad));assert(!decode_settings(bad,d,dr,dm));
    c.step_khz=10;assert(encode_settings(next,0,c,ref,m)&&!same_payload(r,next));
    ref.enabled=true;assert(!encode_settings(next,0,c,ref,m)); // wide REF incompatible
    ref.enabled=false;c.stop_khz=c.start_khz;assert(!encode_settings(next,0,c,ref,m));
    std::cout<<"F5_SETTINGS_CODEC_HOST_PASS\n";
}
