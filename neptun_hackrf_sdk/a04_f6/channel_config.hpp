// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
namespace neptun_config {
// Restricted initial conducted-bench interval, not the hardware tuning range.
struct Channel {
    uint32_t start_mhz,stop_mhz;
    uint8_t lna,vga,amp,hann,average,depth;
    // GCC 9.2 ARM emitted a shared 16-byte anonymous .rodata initializer
    // for the previous aggregate defaults. Force individual initialization
    // stores only; ordinary runtime accesses/copy semantics remain unchanged.
    __attribute__((always_inline)) Channel() {
        volatile Channel* self=this;
        self->start_mhz=89;
        self->stop_mhz=109;
        self->lna=16;
        self->vga=16;
        self->amp=0;
        self->hann=0;
        self->average=1;
        self->depth=80;
    }
};
inline bool valid(const Channel& c){
    return c.start_mhz>=89&&c.stop_mhz<=109&&c.stop_mhz>c.start_mhz&&
        c.stop_mhz-c.start_mhz>=2&&c.lna<=40&&c.lna%8==0&&
        c.vga<=62&&c.vga%2==0&&c.amp<=1&&c.hann<=1&&
        (c.average==1||c.average==2||c.average==4||c.average==8)&&
        (c.depth==40||c.depth==60||c.depth==80);
}
inline uint32_t center(const Channel& c){return (c.start_mhz+c.stop_mhz)*500000u;}
inline uint32_t bar_hz(const Channel& c,unsigned i){return center(c)-10000000u+i*156250u+39063u;}
inline bool included(const Channel& c,unsigned i){
    const auto hz=bar_hz(c,i);
    return hz>=c.start_mhz*1000000u&&hz<c.stop_mhz*1000000u;
}
inline uint32_t enbw_millihz(const Channel& c){return c.hann?117187500u:78125000u;}
inline unsigned adjust(unsigned n,int d,unsigned step,unsigned lo,unsigned hi){
    if(d>0)return n+step<=hi?n+step:n;
    return n>=lo+step?n-step:n;
}
inline void edit(Channel& c,unsigned field,int d){
    if(field==0)c.start_mhz=adjust(c.start_mhz,d,1,89,c.stop_mhz-2);
    else if(field==1)c.stop_mhz=adjust(c.stop_mhz,d,1,c.start_mhz+2,109);
    else if(field==2)c.lna=adjust(c.lna,d,8,0,40);
    else if(field==3)c.vga=adjust(c.vga,d,2,0,62);
    else if(field==4)c.amp^=1u;
    else if(field==5)c.hann^=1u;
    else if(field==6)c.average=d>0?(c.average<8?c.average*2:8):(c.average>1?c.average/2:1);
    else if(field==7)c.depth=adjust(c.depth,d,20,40,80);
}
}
