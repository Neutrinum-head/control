#pragma once
#include <stdint.h>
#include "mod_view.hpp"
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

// Separate diagnostic sidecar; original v5 RF result remains unchanged.
namespace neptun_bt_wire {
constexpr unsigned mod_offset=offset+bytes,mod_bytes=112;
static_assert(mod_offset+mod_bytes<=neptun_rx_result::offset,"MOD sidecar overlap");
inline uint32_t mod_checksum(const volatile uint8_t* p){
    uint32_t h=2166136261u;
    for(unsigned k=1;k<104;++k)h=neptun_spectrum::step(h,p[k]);
    return h;
}
inline void mod_put16(volatile uint8_t* p,uint16_t n){p[0]=uint8_t(n);p[1]=uint8_t(n>>8);}
inline uint16_t mod_get16(const volatile uint8_t* p){return uint16_t(uint16_t(p[0])|(uint16_t(p[1])<<8));}
inline bool publish_mod(volatile uint8_t* b,uint32_t seq,const neptun_mod::View& v){
    if(!seq||!neptun_mod::valid(v))return false;
    auto p=b+mod_offset;p[0]=1;neptun_spectrum::barrier();
    p[1]=0x4d;p[2]=3;p[3]=v.zoom;neptun_spectrum::put32(p+4,seq);
    for(unsigned k=0;k<neptun_mod::slots;++k){mod_put16(p+8+2*k,v.iq[k]);mod_put16(p+52+2*k,v.phase[k]);}
    mod_put16(p+96,v.cv2);mod_put16(p+98,v.kurt);mod_put16(p+100,v.r1sq);mod_put16(p+102,uint16_t(v.rails|(v.count?0x1000u:0u)));
    neptun_spectrum::put32(p+104,mod_checksum(p));neptun_spectrum::put32(p+108,~seq);
    neptun_spectrum::barrier();p[0]=neptun_spectrum::token(seq);neptun_spectrum::barrier();
    return true;
}
inline bool read_mod(const volatile uint8_t* b,uint32_t seq,neptun_mod::View& v){
    const auto p=b+mod_offset;const auto first=p[0];
    if(!seq||first!=neptun_spectrum::token(seq))return false;
    neptun_spectrum::barrier();
    neptun_mod::View tmp; // all members assigned from the validated wire
    for(unsigned k=0;k<neptun_mod::slots;++k){tmp.iq[k]=mod_get16(p+8+2*k);tmp.phase[k]=mod_get16(p+52+2*k);}
    tmp.cv2=mod_get16(p+96);tmp.kurt=mod_get16(p+98);tmp.r1sq=mod_get16(p+100);
    const unsigned packed=mod_get16(p+102);tmp.count=packed&0x1000u?2048u:0u;tmp.rails=uint16_t(packed&0xfffu);tmp.zoom=p[3];
    const bool ok=p[1]==0x4d&&p[2]==3&&!(packed&0xe000u)&&neptun_spectrum::get32(p+4)==seq&&
        neptun_spectrum::get32(p+108)==~seq&&neptun_spectrum::get32(p+104)==mod_checksum(p)&&neptun_mod::valid(tmp);
    neptun_spectrum::barrier();
    if(!ok||p[0]!=first)return false;
    v=tmp;return true;
}
}

namespace neptun_bt_wire {
// Private display settings request after the unchanged native config record.
constexpr unsigned display_offset=448,display_bytes=16;
static_assert(display_offset+display_bytes<=neptun_spectrum::offset+neptun_spectrum::area,"display request bounds");
inline uint32_t display_hash(const volatile uint8_t* p){
    uint32_t h=2166136261u;for(unsigned k=1;k<12;++k)h=neptun_spectrum::step(h,p[k]);return h;
}
inline bool publish_display(volatile uint8_t* b,uint32_t seq,unsigned mode){
    if(!seq||mode>4u)return false;
    auto p=b+display_offset;p[0]=0;neptun_spectrum::barrier();
    p[1]=0x44;p[2]=1;p[3]=uint8_t(mode);
    neptun_spectrum::put32(p+4,seq);neptun_spectrum::put32(p+8,~seq);
    neptun_spectrum::put32(p+12,display_hash(p));neptun_spectrum::barrier();p[0]=0xd6;neptun_spectrum::barrier();return true;
}
inline bool read_display(const volatile uint8_t* b,uint32_t seq,unsigned& mode){
    const auto p=b+display_offset;if(!seq||p[0]!=0xd6)return false;
    neptun_spectrum::barrier();const unsigned m=p[3];
    const bool ok=p[1]==0x44&&p[2]==1&&m<=4u&&neptun_spectrum::get32(p+4)==seq&&
        neptun_spectrum::get32(p+8)==~seq&&neptun_spectrum::get32(p+12)==display_hash(p);
    neptun_spectrum::barrier();if(!ok||p[0]!=0xd6)return false;mode=m;return true;
}
}

namespace neptun_bt_wire {
// Target-private timing sidecar; published before the matching Complete result.
constexpr unsigned perf_offset=464,perf_bytes=24;
static_assert(display_offset+display_bytes<=perf_offset,"PERF/display overlap");
static_assert(perf_offset+perf_bytes<=neptun_spectrum::offset+neptun_spectrum::area,"PERF bounds");
struct PerfTicks { uint32_t rx,dsp; };
inline uint32_t perf_hash(const volatile uint8_t* p){
    uint32_t h=2166136261u;
    for(unsigned k=1;k<20;++k)h=neptun_spectrum::step(h,p[k]);
    return h;
}
inline void publish_perf(volatile uint8_t* b,uint32_t seq,const PerfTicks& v){
    if(!seq)return;
    auto p=b+perf_offset;p[0]=0;neptun_spectrum::barrier();
    p[1]=0x50;p[2]=1;p[3]=0;
    neptun_spectrum::put32(p+4,seq);
    neptun_spectrum::put32(p+8,v.rx);neptun_spectrum::put32(p+12,v.dsp);
    neptun_spectrum::put32(p+16,~seq);neptun_spectrum::put32(p+20,perf_hash(p));
    neptun_spectrum::barrier();p[0]=0xd8;neptun_spectrum::barrier();
}
inline bool read_perf(const volatile uint8_t* b,uint32_t seq,PerfTicks& out){
    const auto p=b+perf_offset;
    if(!seq||p[0]!=0xd8)return false;
    neptun_spectrum::barrier();
    const PerfTicks v{neptun_spectrum::get32(p+8),neptun_spectrum::get32(p+12)};
    const bool ok=p[1]==0x50&&p[2]==1&&!p[3]&&neptun_spectrum::get32(p+4)==seq&&
        neptun_spectrum::get32(p+16)==~seq&&neptun_spectrum::get32(p+20)==perf_hash(p);
    neptun_spectrum::barrier();
    if(!ok||p[0]!=0xd8)return false;
    out=v;return true;
}
}
