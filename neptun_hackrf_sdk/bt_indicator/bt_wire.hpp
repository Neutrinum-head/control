#pragma once
#include <stdint.h>
// Include after the qualified spectrum_wire and rx_result helpers.
// This target-private response is deliberately not a spectrum Frame.
namespace neptun_bt_wire {
constexpr unsigned offset=256, bytes=48;
static_assert(offset+bytes<=neptun_rx_result::offset,"BT result overlap");
struct Result { uint32_t seq,hits,sum,peak; bool clipped; uint16_t rf_peak=0; uint32_t avg_q8=0,act_q8=0; uint32_t valid_samples=0,power_sum=0; };
inline bool valid(const Result& r){
    if(!r.seq||r.hits>12u||r.rf_peak>32768u||(r.clipped&&r.rf_peak))return false;
    if(r.avg_q8>8388608u||r.act_q8>8388608u||(r.clipped&&(r.avg_q8||r.act_q8)))return false;
    if(r.clipped){if(r.valid_samples||r.power_sum)return false;}
    else{
        if(r.valid_samples!=398u&&r.valid_samples!=2034u)return false;
        if(r.power_sum>r.valid_samples*32768u)return false;
        if(r.avg_q8!=(uint64_t(r.power_sum)*256u+r.valid_samples/2u)/r.valid_samples)return false;
        if(r.hits>r.valid_samples/160u)return false;
    }
    if(r.clipped||!r.hits)return !r.hits&&!r.sum&&!r.peak;
    return r.peak>0&&r.peak<=160u*32768u&&r.sum>=r.peak&&r.sum<=r.hits*r.peak;
}
inline uint32_t checksum(const volatile uint8_t* p){
    uint32_t h=2166136261u;
    for(unsigned k=1;k<40;++k)h=neptun_spectrum::step(h,p[k]);
    return h;
}
inline bool publish(volatile uint8_t* b,const Result& r){
    if(!valid(r))return false;
    auto p=b+offset;p[0]=1;neptun_spectrum::barrier();
    p[1]=0x42;p[2]=0x54;p[3]=5;
    neptun_spectrum::put32(p+4,r.seq);
    neptun_spectrum::put32(p+8,r.hits);
    neptun_spectrum::put32(p+12,r.sum);
    neptun_spectrum::put32(p+16,r.peak);
    p[20]=r.clipped?1:0;p[21]=static_cast<uint8_t>(r.rf_peak);p[22]=static_cast<uint8_t>(r.rf_peak>>8);p[23]=0;
    neptun_spectrum::put32(p+24,r.avg_q8);
    neptun_spectrum::put32(p+28,r.act_q8);
    neptun_spectrum::put32(p+32,r.valid_samples);
    neptun_spectrum::put32(p+36,r.power_sum);
    neptun_spectrum::put32(p+40,checksum(p));
    neptun_spectrum::put32(p+44,~r.seq);
    neptun_spectrum::barrier();p[0]=neptun_spectrum::token(r.seq);neptun_spectrum::barrier();
    return true;
}
inline bool read(const volatile uint8_t* b,uint32_t seq,Result& out){
    const auto p=b+offset;const uint8_t first=p[0];
    if(!seq||first!=neptun_spectrum::token(seq))return false;
    neptun_spectrum::barrier();
    Result r{neptun_spectrum::get32(p+4),neptun_spectrum::get32(p+8),
        neptun_spectrum::get32(p+12),neptun_spectrum::get32(p+16),p[20]!=0,static_cast<uint16_t>(uint16_t(p[21])|(uint16_t(p[22])<<8)),neptun_spectrum::get32(p+24),neptun_spectrum::get32(p+28),neptun_spectrum::get32(p+32),neptun_spectrum::get32(p+36)};
    const bool ok=p[1]==0x42&&p[2]==0x54&&p[3]==5&&p[20]<=1&&
        !p[23]&&r.seq==seq&&neptun_spectrum::get32(p+44)==~seq&&
        neptun_spectrum::get32(p+40)==checksum(p)&&valid(r);
    neptun_spectrum::barrier();
    if(!ok||p[0]!=first)return false;
    out=r;return true;
}
}
