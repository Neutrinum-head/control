// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
namespace neptun_spectrum {
constexpr unsigned offset=256, area=256, bins=128, checksum_at=144, packet_size=148;
static_assert(offset+area==512 && checksum_at==16+bins && packet_size<=area,"wire bounds");
struct Frame { uint32_t seq,tick,fft_ticks; uint8_t bars[bins]; };
inline void barrier(){
#if defined(__arm__) || defined(__thumb__)
    asm volatile("dmb" ::: "memory");
#else
    asm volatile("" ::: "memory");
#endif
}
inline uint8_t token(uint32_t seq){return static_cast<uint8_t>(2u+2u*(seq%127u));}
inline uint32_t step(uint32_t h,uint8_t b){return (h^b)*16777619u;}
inline void put32(volatile uint8_t* p,uint32_t n){for(unsigned i=0;i<4;++i)p[i]=static_cast<uint8_t>(n>>(8*i));}
inline uint32_t get32(const volatile uint8_t* p){uint32_t n=0;for(unsigned i=0;i<4;++i)n|=uint32_t(p[i])<<(8*i);return n;}
inline uint32_t checksum(const volatile uint8_t* p){uint32_t h=2166136261u;for(unsigned i=1;i<checksum_at;++i)h=step(h,p[i]);return h;}
inline bool empty(const volatile uint8_t* b){for(unsigned i=0;i<area;++i)if(b[offset+i])return false;return true;}
inline void publish(volatile uint8_t* b,const Frame& f){
    if(!f.seq)return;
    auto p=b+offset;p[0]=1;barrier();
    p[1]=1;p[2]=0;p[3]=0;put32(p+4,f.seq);put32(p+8,f.tick);put32(p+12,f.fft_ticks);
    for(unsigned i=0;i<bins;++i)p[16+i]=f.bars[i];
    put32(p+checksum_at,checksum(p));barrier();p[0]=token(f.seq);barrier();
}
inline bool read(const volatile uint8_t* b,Frame& f){
    auto p=b+offset;const auto first=p[0];
    if(first<2u||(first&1u))return false;
    barrier();uint32_t h=2166136261u;
    const auto version=p[1],reserved0=p[2],reserved1=p[3];
    h=step(step(step(h,version),reserved0),reserved1);
    uint32_t values[3]={0,0,0};
    for(unsigned i=0;i<12;++i){const auto v=p[4+i];h=step(h,v);values[i/4]|=uint32_t(v)<<(8*(i%4));}
    bool valid=true;
    for(unsigned i=0;i<bins;++i){const auto v=p[16+i];f.bars[i]=v;h=step(h,v);if(v>80)valid=false;}
    const uint32_t check=get32(p+checksum_at);barrier();
    if(!valid||version!=1||reserved0||reserved1||!values[0]||h!=check||first!=p[0]||first!=token(values[0]))return false;
    f.seq=values[0];f.tick=values[1];f.fft_ticks=values[2];return true;
}
}
