// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
namespace neptun_config_wire {
constexpr unsigned offset=432,bytes=16;
static_assert(neptun_rx_result::offset+neptun_rx_result::bytes<=offset,"result overlap");
static_assert(offset+bytes<=neptun_spectrum::offset+neptun_spectrum::area,"config bounds");
struct Request { uint8_t window,shift,blocks,page; };
inline unsigned size(const Request& r){return 256u<<r.shift;}
inline unsigned pages(const Request& r){return 2u<<r.shift;}
inline bool valid(const Request& r){
    return r.window<=2&&r.shift<=3&&
        (r.blocks==1||r.blocks==2||r.blocks==4||r.blocks==8)&&
        r.blocks<=(8u>>r.shift)&&r.page<pages(r);
}
inline uint8_t mode(const Request& r){return uint8_t(r.window|(r.shift<<2));}
inline bool publish(volatile uint8_t* b,uint32_t seq,const Request& r){
    if(!seq||!valid(r))return false;
    auto p=b+offset;p[0]=0;neptun_spectrum::barrier();
    p[1]=2;p[2]=uint8_t(mode(r)|(r.page<<4));p[3]=r.blocks;
    neptun_spectrum::put32(p+4,seq);neptun_spectrum::put32(p+8,~seq);
    uint32_t h=2166136261u;
    for(unsigned i=1;i<12;++i)h=neptun_spectrum::step(h,p[i]);
    neptun_spectrum::put32(p+12,h);neptun_spectrum::barrier();p[0]=0xc6;
    neptun_spectrum::barrier();return true;
}
inline bool read(const volatile uint8_t* b,uint32_t seq,Request& r){
    const auto p=b+offset;
    if(!seq||p[0]!=0xc6)return false;
    neptun_spectrum::barrier();
    uint32_t h=2166136261u;
    for(unsigned i=1;i<12;++i)h=neptun_spectrum::step(h,p[i]);
    const uint8_t packed=p[2];
    Request t{uint8_t(packed&3u),uint8_t((packed>>2)&3u),p[3],uint8_t(packed>>4)};
    const bool ok=p[1]==2&&valid(t)&&neptun_spectrum::get32(p+4)==seq&&
        neptun_spectrum::get32(p+8)==~seq&&neptun_spectrum::get32(p+12)==h;
    neptun_spectrum::barrier();
    if(!ok||p[0]!=0xc6)return false;
    r=t;return true;
}
// A page read cannot begin or replace an acquisition.
struct Cursor {
    uint32_t first{0};uint8_t setting{0},blocks{0},next{0};
    void clear(){first=0;next=0;}
    bool begin(uint32_t id,const Request& r){
        clear();
        if(!valid(r)||r.page||!id||id>UINT32_MAX-(pages(r)-1))return false;
        first=id;setting=mode(r);blocks=r.blocks;next=1;return true;
    }
    bool take(uint32_t id,const Request& r){
        if(!first||!valid(r)||!r.page||next!=r.page||
           mode(r)!=setting||blocks!=r.blocks||id!=first+r.page)return false;
        ++next;return true;
    }
};
}
