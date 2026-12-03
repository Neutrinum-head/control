// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
// Include after spectrum_wire and rx_result in the same namespace context.
namespace neptun_config_wire {
constexpr unsigned offset=432,bytes=16;
static_assert(neptun_rx_result::offset+neptun_rx_result::bytes<=offset,"result overlap");
static_assert(offset+bytes<=neptun_spectrum::offset+neptun_spectrum::area,"config bounds");
inline bool valid(uint8_t w,uint8_t n){return w<=1&&(n==1||n==2||n==4||n==8);}
inline bool publish(volatile uint8_t* b,uint32_t seq,uint8_t w,uint8_t n){
    if(!seq||!valid(w,n))return false;
    auto p=b+offset;p[0]=0;neptun_spectrum::barrier();
    p[1]=1;p[2]=w;p[3]=n;
    neptun_spectrum::put32(p+4,seq);neptun_spectrum::put32(p+8,~seq);
    uint32_t h=2166136261u;
    for(unsigned i=1;i<12;++i)h=neptun_spectrum::step(h,p[i]);
    neptun_spectrum::put32(p+12,h);neptun_spectrum::barrier();p[0]=0xc6;
    neptun_spectrum::barrier();return true;
}
inline bool read(const volatile uint8_t* b,uint32_t seq,uint8_t& w,uint8_t& n){
    const auto p=b+offset;
    if(!seq||p[0]!=0xc6)return false;
    neptun_spectrum::barrier();
    uint32_t h=2166136261u;
    for(unsigned i=1;i<12;++i)h=neptun_spectrum::step(h,p[i]);
    const auto ww=p[2],nn=p[3];
    const bool ok=p[1]==1&&valid(ww,nn)&&neptun_spectrum::get32(p+4)==seq&&
        neptun_spectrum::get32(p+8)==~seq&&neptun_spectrum::get32(p+12)==h;
    neptun_spectrum::barrier();
    if(!ok||p[0]!=0xc6)return false;
    w=ww;n=nn;return true;
}
}
