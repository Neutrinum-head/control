// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
namespace neptun_config_wire {
constexpr unsigned offset=432,bytes=16;
static_assert(neptun_rx_result::offset+neptun_rx_result::bytes<=offset,"result overlap");
static_assert(offset+bytes<=neptun_spectrum::offset+neptun_spectrum::area,"config bounds");
struct Request { uint8_t window,shift,blocks,page; uint8_t settle{0}; bool bulk{false}; bool stream{false}; };
inline unsigned size(const Request& r){return 256u<<r.shift;}
inline unsigned pages(const Request& r){return 2u<<r.shift;}
inline bool valid(const Request& r){
    return r.window<=2&&r.shift<=3&&
        (r.blocks==1||r.blocks==2||r.blocks==4||r.blocks==8)&&
        r.blocks<=8u&&r.page<pages(r)&&r.settle<=2&&(!r.bulk?(!r.settle&&!r.stream):(!r.page));
}
inline uint8_t mode(const Request& r){return uint8_t(r.window|(r.shift<<2));}
inline bool publish(volatile uint8_t* b,uint32_t seq,const Request& r){
    if(!seq||!valid(r))return false;
    auto p=b+offset;p[0]=0;neptun_spectrum::barrier();
    p[1]=r.bulk?3:2;p[2]=uint8_t(mode(r)|((r.bulk?(r.settle|(r.stream?4u:0u)):r.page)<<4));p[3]=r.blocks;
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
    const bool bulk=p[1]==3;
    Request t{uint8_t(packed&3u),uint8_t((packed>>2)&3u),p[3],uint8_t(bulk?0:packed>>4),uint8_t(bulk?(packed>>4)&3u:0),bulk,bulk&&bool(packed&0x40u)};
    const bool ok=(p[1]==2||(bulk&&!(packed&0x80u)))&&valid(t)&&neptun_spectrum::get32(p+4)==seq&&
        neptun_spectrum::get32(p+8)==~seq&&neptun_spectrum::get32(p+12)==h;
    neptun_spectrum::barrier();
    if(!ok||p[0]!=0xc6)return false;
    r=t;return true;
}
// F4: immutable M4-owned bins, exported only after complete DMA retirement.
// All addresses are checked before M0 dereferences. No M0 pointer is sent to M4.
// Descriptor occupies the old spectrum packet region; CSV commands are serialized.
constexpr uint16_t bulk_generation=0x4e34, captured_generation=0x4e35;
// Preserve F4 sample selection: one block unless the requested FFT/AVG needs more.
inline unsigned stream_blocks(const Request& r){return valid(r)&&r.stream?(size(r)*r.blocks>2048u?r.blocks:1u):0u;}
// Current slot is immutable during FFT; the other slot alone may be in DMA.
constexpr unsigned stream_slots=2;
struct StreamCursor {
    unsigned total,used{0};
    unsigned slot()const{return used&1u;}
    unsigned next_slot()const{return slot()^1u;}
    bool more()const{return used<total&&total-used>1;}
    bool advance(){if(!more())return false;++used;return true;}
};
// A 1 kHz tick interval of >=3 guarantees at least 2 ms elapsed despite
// phase quantization. Only a verified early retune to the same next RF qualifies.
inline bool pretune_settled(uint32_t now,uint32_t tuned){return now-tuned>=3u;}
constexpr uint32_t bulk_lo=0x10000000u,bulk_hi=0x10020000u;
struct Bulk {uint32_t seq,address,tick,fft_ticks,count,digest;};
inline bool bulk_address(uint32_t address,unsigned n){
    return n>=256&&n<=2048&&!(n&(n-1))&&!(address&3u)&&address>=bulk_lo&&address<=bulk_hi-n;
}
inline uint32_t bulk_digest(const volatile uint8_t* p,const volatile uint8_t* bins,unsigned n){
    uint32_t h=2166136261u;
    for(unsigned i=4;i<24;++i)h=neptun_spectrum::step(h,p[i]);
    for(unsigned i=0;i<n;++i)h=neptun_spectrum::step(h,bins[i]);
    return h;
}
inline void publish_bulk(volatile uint8_t* b,uint32_t id,uint32_t address,const uint8_t* bins,unsigned n,uint32_t tick,uint32_t fft_ticks){
    auto p=b+neptun_spectrum::offset;p[0]=0;neptun_spectrum::barrier();
    if(!id||!bulk_address(address,n))return;
    neptun_spectrum::put32(p+4,id);neptun_spectrum::put32(p+8,address);
    neptun_spectrum::put32(p+12,tick);neptun_spectrum::put32(p+16,fft_ticks);neptun_spectrum::put32(p+20,n);
    neptun_spectrum::put32(p+24,bulk_digest(p,bins,n));
    neptun_spectrum::barrier();p[0]=0xb4;neptun_spectrum::barrier();
}
inline bool read_bulk(const volatile uint8_t* b,uint32_t id,unsigned n,Bulk& v){
    auto p=b+neptun_spectrum::offset;if(p[0]!=0xb4)return false;
    neptun_spectrum::barrier();
    v.seq=neptun_spectrum::get32(p+4);v.address=neptun_spectrum::get32(p+8);
    v.tick=neptun_spectrum::get32(p+12);v.fft_ticks=neptun_spectrum::get32(p+16);
    v.count=neptun_spectrum::get32(p+20);v.digest=neptun_spectrum::get32(p+24);
    return id&&v.seq==id&&v.count==n&&bulk_address(v.address,n);
}
inline bool copy_bulk(const volatile uint8_t* b,const Bulk& v,const volatile uint8_t* source,uint8_t* dest){
    auto p=b+neptun_spectrum::offset;
    uint32_t h=2166136261u;for(unsigned i=4;i<24;++i)h=neptun_spectrum::step(h,p[i]);
    bool valid=true;
    for(unsigned i=0;i<v.count;++i){const auto x=source[i];dest[i]=x;h=neptun_spectrum::step(h,x);if(x>80)valid=false;}
    neptun_spectrum::barrier();
    return valid&&h==v.digest&&p[0]==0xb4&&neptun_spectrum::get32(p+4)==v.seq;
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
