// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_csv_wire {
// Separate transaction type in the already owned 256-byte spectrum area.
// Existing RF request/result ABI unchanged. Serialized, synchronous only.
constexpr unsigned off=neptun_spectrum::offset,tag=neptun_config_wire::offset,capacity=144,check=12+capacity;
static_assert(off+check+4<=neptun_rx_result::offset,"CSV overlap");
constexpr uint8_t discriminator=0xc7,version=2;
enum Op:uint8_t { Begin=1,Feed=2,Finish=3,Meta=4,Page=5,Abort=6,View=7,Load=8 };
struct Packet {uint32_t seq;uint8_t op,n;uint8_t data[capacity];};
inline uint32_t digest(const volatile uint8_t* p,unsigned n){
    uint32_t h=2166136261u;
    for(unsigned i=1;i<12+n;++i)h=neptun_spectrum::step(h,p[i]);
    return h;
}
__attribute__((noipa)) inline bool write(volatile uint8_t* b,const Packet& r,bool response){
    if(!r.seq||r.op<Begin||r.op>Load||r.n>capacity)return false;
    auto p=b+off;p[0]=0;neptun_spectrum::barrier();
    p[1]=version;p[2]=r.op;p[3]=r.n;neptun_spectrum::put32(p+4,r.seq);
    neptun_spectrum::put32(p+8,~r.seq);
    for(unsigned i=0;i<r.n;++i)p[12+i]=r.data[i];
    neptun_spectrum::put32(p+check,digest(p,r.n));
    neptun_spectrum::barrier();p[0]=response?0x72:0x71;neptun_spectrum::barrier();
    if(!response){b[tag]=discriminator;neptun_spectrum::barrier();}
    return true;
}
__attribute__((noipa)) inline bool read(const volatile uint8_t* b,Packet& r,bool response){
    auto p=b+off;const uint8_t mark=response?0x72:0x71;
    if(p[0]!=mark)return false;
    neptun_spectrum::barrier();
    const unsigned n=p[3];const uint32_t seq=neptun_spectrum::get32(p+4);
    if(n>capacity||p[1]!=version||p[2]<Begin||p[2]>Load||!seq||
       neptun_spectrum::get32(p+8)!=~seq)return false;
    r.seq=seq;r.op=p[2];r.n=uint8_t(n);
    for(unsigned i=0;i<n;++i)r.data[i]=p[12+i];
    const auto ok=neptun_spectrum::get32(p+check)==digest(p,n);
    neptun_spectrum::barrier();return ok&&p[0]==mark;
}
}
