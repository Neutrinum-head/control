// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
namespace neptun_config_wire {
constexpr unsigned offset=432,bytes=16;
static_assert(neptun_rx_result::offset+neptun_rx_result::bytes<=offset,"result overlap");
static_assert(offset+bytes<=neptun_spectrum::offset+neptun_spectrum::area,"config bounds");
struct Request { uint8_t window,shift,blocks,page; uint8_t settle{0}; bool bulk{false}; bool stream{false}; bool reuse{false}; bool early{false}; uint8_t narrow_shift{0}; };
inline unsigned size(const Request& r){return 256u<<r.shift;}
inline unsigned pages(const Request& r){return 2u<<r.shift;}
inline bool valid(const Request& r){
    return r.window<=2&&r.shift<=3&&
        (r.blocks==1||r.blocks==2||r.blocks==4||r.blocks==8)&&
        r.blocks<=8u&&r.page<pages(r)&&r.settle<=2&&(!r.bulk?(!r.settle&&!r.stream):(!r.page))&&(!r.reuse||(r.bulk&&r.stream&&size(r)*r.blocks<=2048u))&&(!r.early||(r.bulk&&!r.stream&&!r.reuse))&&r.narrow_shift<=9&&
        (!r.narrow_shift||(r.bulk&&!r.stream&&!r.reuse&&!r.early));
}
inline uint8_t mode(const Request& r){return uint8_t(r.window|(r.shift<<2));}
inline bool publish(volatile uint8_t* b,uint32_t seq,const Request& r){
    if(!seq||!valid(r))return false;
    auto p=b+offset;p[0]=0;neptun_spectrum::barrier();
    p[1]=r.bulk?uint8_t(3u+r.narrow_shift):2u;p[2]=uint8_t(mode(r)|((r.bulk?(r.settle|(r.stream?4u:0u)|((r.reuse||r.early)?8u:0u)):r.page)<<4));p[3]=r.blocks;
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
    const uint8_t version=p[1];
    const bool bulk=version>=3&&version<=12;
    Request t{uint8_t(packed&3u),uint8_t((packed>>2)&3u),p[3],uint8_t(bulk?0:packed>>4),uint8_t(bulk?(packed>>4)&3u:0),bulk,bulk&&bool(packed&0x40u),bulk&&bool(packed&0x40u)&&bool(packed&0x80u),bulk&&!bool(packed&0x40u)&&bool(packed&0x80u)};
    t.narrow_shift=bulk?uint8_t(version-3u):0;
    const bool ok=(version==2||bulk)&&valid(t)&&neptun_spectrum::get32(p+4)==seq&&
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
// Number of tail samples actually read by target_dsp per capture.
inline unsigned stream_tail_samples(const Request& r){const unsigned n=size(r);return n*r.blocks>2048u?n:n*r.blocks;}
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
// A single M0-owned grant after verified RETUNE. It is disjoint from RF,
// result, bulk and CSV packets. No cross-core clock assumption.
constexpr unsigned grant_offset=448;
static_assert(grant_offset>=offset+bytes&&grant_offset+12<=512,"grant bounds");
inline void clear_grant(volatile uint8_t* b){
    b[grant_offset]=0;neptun_spectrum::barrier();
}
inline void grant(volatile uint8_t* b,uint32_t id){
    if(!id||id==UINT32_MAX)return;
    auto q=b+grant_offset;q[0]=0;neptun_spectrum::barrier();
    neptun_spectrum::put32(q+4,id);neptun_spectrum::put32(q+8,~id);
    neptun_spectrum::barrier();q[0]=0x95;neptun_spectrum::barrier();
}
inline bool granted(const volatile uint8_t* b,uint32_t id){
    auto q=b+grant_offset;if(!id||id==UINT32_MAX||q[0]!=0x95)return false;
    neptun_spectrum::barrier();
    const bool ok=neptun_spectrum::get32(q+4)==id&&neptun_spectrum::get32(q+8)==~id;
    neptun_spectrum::barrier();return ok&&q[0]==0x95;
}
// Tile completion during a persistent RX session is NOT physical quiescence.
constexpr unsigned tile_status_offset=460,stop_ack_offset=476;
static_assert(grant_offset+12<=tile_status_offset&&tile_status_offset+16<=stop_ack_offset&&stop_ack_offset+16<=512,"session wire bounds");
inline void session_status(volatile uint8_t* b,unsigned off,uint32_t id,neptun_rx_result::Status st){
    neptun_rx_result::publish(b+off-neptun_rx_result::offset,id,st);
}
inline neptun_rx_result::Status session_read(const volatile uint8_t* b,unsigned off,uint32_t id){
    return neptun_rx_result::read(b+off-neptun_rx_result::offset,id);
}
// Independent, sequence-checked failure detail. Does not imply DMA quiet.
// Finite-only release proof, disjoint from profiling. Not a session STOP ACK.
constexpr unsigned early_release_offset=stop_ack_offset;
constexpr unsigned ring_diag_offset=492;
static_assert(stop_ack_offset+16<=ring_diag_offset&&ring_diag_offset+12<=512,"ring diagnostic bounds");
inline void ring_diag_publish(volatile uint8_t* b,uint32_t id,uint8_t reason){
    auto p=b+ring_diag_offset;p[0]=0;neptun_spectrum::barrier();
    p[1]=reason;p[2]=uint8_t(~reason);p[3]=0;
    neptun_spectrum::put32(p+4,id);neptun_spectrum::put32(p+8,~id);
    neptun_spectrum::barrier();p[0]=0xd4;neptun_spectrum::barrier();
}
inline uint8_t ring_diag_read(const volatile uint8_t* b,uint32_t id){
    auto p=b+ring_diag_offset;if(!id||p[0]!=0xd4)return 0;
    neptun_spectrum::barrier();const uint8_t v=p[1];
    const bool ok=(v<=6||v==8)&&p[2]==uint8_t(~v)&&p[3]==0&&neptun_spectrum::get32(p+4)==id&&neptun_spectrum::get32(p+8)==~id;
    neptun_spectrum::barrier();return ok&&p[0]==0xd4?v:0;
}
// Finite-recovery profiling: reuse the inactive experimental grant/tile area.
// Never used concurrently with stream/reuse or CSV. Independent of result validity.
constexpr unsigned profile_offset=448,profile_bytes=28;
static_assert(profile_offset==grant_offset&&profile_offset+profile_bytes==stop_ack_offset,"profile overlay");
struct Timing {uint32_t settle{},capture{},dsp{},total{};};
inline uint32_t timing_digest(const volatile uint8_t* p){
    uint32_t h=2166136261u;for(unsigned i=4;i<24;++i)h=neptun_spectrum::step(h,p[i]);return h;
}
inline void timing_publish(volatile uint8_t* b,uint32_t id,const Timing& t){
    auto p=b+profile_offset;p[0]=0;neptun_spectrum::barrier();
    neptun_spectrum::put32(p+4,id);neptun_spectrum::put32(p+8,t.settle);
    neptun_spectrum::put32(p+12,t.capture);neptun_spectrum::put32(p+16,t.dsp);
    neptun_spectrum::put32(p+20,t.total);neptun_spectrum::put32(p+24,timing_digest(p));
    neptun_spectrum::barrier();p[0]=0xd5;neptun_spectrum::barrier();
}
inline bool timing_read(const volatile uint8_t* b,uint32_t id,Timing& t){
    auto p=b+profile_offset;if(!id||p[0]!=0xd5)return false;
    neptun_spectrum::barrier();
    Timing q{neptun_spectrum::get32(p+8),neptun_spectrum::get32(p+12),neptun_spectrum::get32(p+16),neptun_spectrum::get32(p+20)};
    const bool ok=neptun_spectrum::get32(p+4)==id&&q.total<=3000u&&q.settle<=q.total&&q.capture<=q.total-q.settle&&q.dsp<=q.total-q.settle-q.capture&&neptun_spectrum::get32(p+24)==timing_digest(p);
    neptun_spectrum::barrier();if(!ok||p[0]!=0xd5)return false;t=q;return true;
}
// One sweep's accepted tiles; two clock domains are compared only as durations.
// LCD time is separately observed on M0 and may overlap the M4 interval.
struct Profile {
    uint32_t sum[5]{},count{};bool bad=false,valid=false;
    uint16_t latest[6]{};
    void reset(){for(auto& x:sum){x=0;}count=0;bad=false;valid=false;}
    void add(uint32_t tune,uint32_t roundtrip,uint32_t accept,const Timing& t,bool ok){
        if(!ok||tune>3000u||roundtrip>3000u||accept>3000u||count>=2048u||t.total>roundtrip+2u){bad=true;return;}
        ++count;sum[0]+=tune;sum[1]+=t.settle;sum[2]+=t.capture;sum[3]+=t.dsp;
        sum[4]+=(roundtrip>=t.total?roundtrip-t.total:0u)+accept+t.total-t.settle-t.capture-t.dsp;
    }
    void finish(uint32_t paint){
        valid=!bad&&count&&paint<=600000u;
        if(valid)for(unsigned i=0;i<6;++i){const auto v=((i==5?paint:sum[i])*10u+count/2u)/count;latest[i]=uint16_t(v>999?999:v);}
        for(auto& x:sum){x=0;}
        count=0;bad=false;
    }
};
struct Prefetch {
    uint32_t id{0};uint8_t slot{0},settings{0},avg{0};
    bool take(uint32_t next,const Request& r,unsigned& out){
        const bool ok=r.reuse&&next&&id==next&&settings==mode(r)&&avg==r.blocks&&slot<2;
        if(ok)out=slot;
        id=0;return ok;
    }
    void save(uint32_t current,const Request& r,unsigned s){
        if(current&&current!=UINT32_MAX&&s<2&&stream_blocks(r)==1){
            slot=uint8_t(s);settings=mode(r);avg=r.blocks;id=current+1;
        }
    }
};
constexpr uint32_t bulk_lo=0x10000000u,bulk_hi=0x10020000u;
struct Bulk {uint32_t seq,address,tick,fft_ticks,count,digest;uint8_t flags;};
inline bool bulk_address(uint32_t address,unsigned n){
    return n>=256&&n<=2048&&!(n&(n-1))&&!(address&3u)&&address>=bulk_lo&&address<=bulk_hi-n;
}
inline uint32_t bulk_digest(const volatile uint8_t* p,const volatile uint8_t* bins,unsigned n){
    uint32_t h=2166136261u;
    for(unsigned i=4;i<24;++i)h=neptun_spectrum::step(h,p[i]);
    h=neptun_spectrum::step(h,p[28]);
    // All accepted FFT extents are multiples of four; preserve byte order
    // and each FNV step, including the general tail for host callers.
    unsigned i=0;
    for(;n-i>=4;i+=4){
        h=neptun_spectrum::step(h,bins[i]);
        h=neptun_spectrum::step(h,bins[i+1]);
        h=neptun_spectrum::step(h,bins[i+2]);
        h=neptun_spectrum::step(h,bins[i+3]);
    }
    for(;i<n;++i)h=neptun_spectrum::step(h,bins[i]);
    return h;
}
inline void publish_bulk(volatile uint8_t* b,uint32_t id,uint32_t address,const uint8_t* bins,unsigned n,uint32_t tick,uint32_t fft_ticks,uint8_t flags=0){
    auto p=b+neptun_spectrum::offset;p[0]=0;neptun_spectrum::barrier();
    if(!id||!bulk_address(address,n))return;
    neptun_spectrum::put32(p+4,id);neptun_spectrum::put32(p+8,address);
    neptun_spectrum::put32(p+12,tick);neptun_spectrum::put32(p+16,fft_ticks);neptun_spectrum::put32(p+20,n);
    p[28]=flags;
    neptun_spectrum::put32(p+24,bulk_digest(p,bins,n));
    neptun_spectrum::barrier();p[0]=0xb4;neptun_spectrum::barrier();
}
inline bool read_bulk(const volatile uint8_t* b,uint32_t id,unsigned n,Bulk& v){
    auto p=b+neptun_spectrum::offset;if(p[0]!=0xb4)return false;
    neptun_spectrum::barrier();
    v.seq=neptun_spectrum::get32(p+4);v.address=neptun_spectrum::get32(p+8);
    v.tick=neptun_spectrum::get32(p+12);v.fft_ticks=neptun_spectrum::get32(p+16);
    v.count=neptun_spectrum::get32(p+20);v.digest=neptun_spectrum::get32(p+24);v.flags=p[28];
    return id&&v.seq==id&&v.count==n&&v.flags<=3&&bulk_address(v.address,n);
}
inline bool copy_bulk(const volatile uint8_t* b,const Bulk& v,const volatile uint8_t* source,uint8_t* dest){
    auto p=b+neptun_spectrum::offset;
    uint32_t h=2166136261u;for(unsigned i=4;i<24;++i)h=neptun_spectrum::step(h,p[i]);
    h=neptun_spectrum::step(h,p[28]);
    bool valid=p[28]==v.flags;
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
