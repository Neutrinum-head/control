#pragma once
#include <stdint.h>
#include <stddef.h>
namespace neptun_trace {
constexpr unsigned offset=256, slot_size=32, slots=8, capacity=512;
constexpr uint8_t marker=0xA5, version=1;
struct Record { uint8_t event; uint32_t words[6]; };
inline void barrier(){
#if defined(__arm__) || defined(__thumb__)
    __asm__ volatile("dmb" ::: "memory");
#else
    __asm__ volatile("" ::: "memory"); // sequential host model only
#endif
}
inline uint32_t load32(const uint8_t* p){
    uint32_t v=0; for(unsigned i=0;i<4;++i)v|=uint32_t(p[i])<<(8*i); return v;
}
inline void store32(uint8_t* p,uint32_t v){
    for(unsigned i=0;i<4;++i)p[i]=uint8_t(v>>(8*i));
}
inline uint32_t check(const uint8_t* p){
    uint32_t h=2166136261u; for(unsigned i=1;i<28;++i){h^=p[i];h*=16777619u;} return h;
}
// Only while M4 is stopped, before launch. No reuse while M4 owns the channel.
inline void clear(volatile uint8_t* b){
    for(unsigned i=0;i<slots;++i){b[offset+i*slot_size]=0;}
    barrier();
}
// Single writer per slot; ISR-safe primitive, no mutex, allocation or retry.
inline bool publish(volatile uint8_t* b,unsigned slot,const Record& r){
    if(slot>=slots||!r.event)return false;
    volatile uint8_t* p=b+offset+slot*slot_size;
    if(p[0]!=0)return false;
    uint8_t tmp[slot_size]{};tmp[1]=version;tmp[2]=r.event;tmp[3]=uint8_t(slot);
    for(unsigned i=0;i<6;++i)store32(tmp+4+4*i,r.words[i]);
    store32(tmp+28,check(tmp));
    for(unsigned i=1;i<slot_size;++i)p[i]=tmp[i];
    barrier();p[0]=marker;barrier();return true;
}
inline bool read(const volatile uint8_t* b,unsigned slot,Record& out){
    if(slot>=slots)return false;
    const volatile uint8_t* p=b+offset+slot*slot_size;
    if(p[0]!=marker)return false;
    barrier();uint8_t tmp[slot_size]{};
    for(unsigned i=1;i<slot_size;++i)tmp[i]=p[i];
    barrier();
    if(p[0]!=marker||tmp[1]!=version||!tmp[2]||tmp[3]!=slot||load32(tmp+28)!=check(tmp))return false;
    out.event=tmp[2];for(unsigned i=0;i<6;++i)out.words[i]=load32(tmp+4+4*i);return true;
}
static_assert(offset+slots*slot_size==capacity,"wire bounds");
}
