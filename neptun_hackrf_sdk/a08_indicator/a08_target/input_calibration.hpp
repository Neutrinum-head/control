// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
// Calibration reference contract, test-only until actual measured data and
// persistent storage are qualified. Units: signed tenths of dB/dBm.
namespace neptun_indicator::input_calibration {
struct Key {
    uint64_t start,stop;
    uint32_t rate,width;
    uint8_t lna,vga,amp,dc;
};
inline bool equal(Key a,Key b){
    return a.start==b.start&&a.stop==b.stop&&a.rate==b.rate&&a.width==b.width&&
        a.lna==b.lna&&a.vga==b.vga&&a.amp==b.amp&&a.dc==b.dc;
}
struct Point {int16_t dbfs,dbm;};
struct Curve {Key key;Point low,high;};
inline bool valid(const Curve& c){
    const auto& k=c.key;const auto a=c.low,b=c.high;
    const int measured=int(b.dbfs)-a.dbfs,known=int(b.dbm)-a.dbm;
    return k.start<k.stop&&k.stop<=7000000000ULL&&
        (k.rate==5000000||k.rate==10000000||k.rate==20000000)&&
        k.width>0&&k.width<=k.rate/2&&k.lna<=40&&k.lna%8==0&&
        k.vga<=62&&k.vga%2==0&&k.amp<=1&&k.dc<=2&&
        a.dbfs>=-1600&&b.dbfs<=0&&a.dbm>=-1600&&b.dbm<=0&&
        measured>=60&&known>=60&&measured-known>=-10&&measured-known<=10;
}
inline bool convert(const Curve& c,Key k,int16_t dbfs,bool fresh,bool overload,int16_t& dbm){
    if(!fresh||overload||!valid(c)||!equal(c.key,k)||dbfs<c.low.dbfs||dbfs>c.high.dbfs)return false;
    const int span=int(c.high.dbfs)-c.low.dbfs;
    const int offset=(int(dbfs)-c.low.dbfs)*(int(c.high.dbm)-c.low.dbm);
    dbm=int16_t(c.low.dbm+(offset+span/2)/span);return true;
}
}
