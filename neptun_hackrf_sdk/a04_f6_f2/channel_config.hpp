// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
namespace neptun_config {
constexpr uint32_t max_khz=7100000u,min_span=2000u,max_span=20000u;
struct Channel {
    uint32_t start_khz,stop_khz,step_khz;
    uint8_t lna,vga,amp,hann,average,depth;
    // Preserve F6 scalar initialization, preventing anonymous .rodata.
    __attribute__((always_inline)) Channel(){
        volatile Channel* self=this;
        self->start_khz=89000;self->stop_khz=109000;self->step_khz=1000;
        self->lna=16;self->vga=16;self->amp=0;self->hann=0;self->average=1;self->depth=80;
    }
};
inline bool valid_step(uint32_t n){
    return n==1||n==10||n==100||n==1000||n==10000||n==100000||n==1000000;
}
inline bool valid(const Channel& c){
    return c.stop_khz<=max_khz&&c.stop_khz>c.start_khz&&
        c.stop_khz-c.start_khz>=min_span&&c.stop_khz-c.start_khz<=max_span&&valid_step(c.step_khz)&&
        c.lna<=40&&c.lna%8==0&&c.vga<=62&&c.vga%2==0&&c.amp<=1&&c.hann<=1&&
        (c.average==1||c.average==2||c.average==4||c.average==8)&&
        (c.depth==40||c.depth==60||c.depth==80);
}
inline int64_t center(const Channel& c){return int64_t(c.start_khz+c.stop_khz)*500;}
inline int32_t offset_hz(unsigned i){return int32_t(i*156250u+39063u)-10000000;}
inline int64_t bar_hz(const Channel& c,unsigned i){return center(c)+offset_hz(i);}
inline int32_t relative_hz(const Channel& c,unsigned i){
    return int32_t((c.stop_khz-c.start_khz)*500u)+offset_hz(i);
}
inline bool included(const Channel& c,unsigned i){
    const auto r=relative_hz(c,i);
    return i<128&&r>=0&&uint32_t(r)<(c.stop_khz-c.start_khz)*1000u;
}
inline unsigned xpixel(const Channel& c,unsigned i){
    return uint32_t(relative_hz(c,i))*197u/((c.stop_khz-c.start_khz)*1000u);
}
inline uint32_t peak_tenth_mhz(const Channel& c,unsigned i){
    // Round using a bounded relative Hz value and 32-bit kHz arithmetic.
    const int32_t r=relative_hz(c,i);
    return (c.start_khz+uint32_t((r+500)/1000)+50u)/100u;
}
inline uint32_t enbw_millihz(const Channel& c){return c.hann?117187500u:78125000u;}
inline unsigned adjust(unsigned n,int d,unsigned step,unsigned lo,unsigned hi){
    if(d>0)return step>hi-n?hi:n+step;
    return step>n-lo?lo:n-step;
}
inline void edit(Channel& c,unsigned field,int d){
    if(!valid(c))return;
    if(field==0){
        const uint32_t lo=c.stop_khz>max_span?c.stop_khz-max_span:0;
        c.start_khz=adjust(c.start_khz,d,c.step_khz,lo,c.stop_khz-min_span);
    }else if(field==1){
        const uint32_t hi=c.start_khz+max_span<max_khz?c.start_khz+max_span:max_khz;
        c.stop_khz=adjust(c.stop_khz,d,c.step_khz,c.start_khz+min_span,hi);
    }else if(field==2)c.lna=adjust(c.lna,d,8,0,40);
    else if(field==3)c.vga=adjust(c.vga,d,2,0,62);
    else if(field==4)c.amp^=1u;
    else if(field==5)c.hann^=1u;
    else if(field==6)c.average=d>0?(c.average<8?c.average*2:8):(c.average>1?c.average/2:1);
    else if(field==7)c.depth=adjust(c.depth,d,20,40,80);
    else if(field==8){
        const uint32_t span=c.stop_khz-c.start_khz;
        c.start_khz=adjust(c.start_khz,d,c.step_khz,0,max_khz-span);
        c.stop_khz=c.start_khz+span;
    }else if(field==9){
        c.step_khz=d>0?(c.step_khz<1000000u?c.step_khz*10u:1u):(c.step_khz>1?c.step_khz/10u:1000000u);
    }
}
// Draft endpoints are independent. Only valid() authorizes APPLY/START.
inline void edit_draft(Channel& c,unsigned field,int d){
    if(field==0)c.start_khz=adjust(c.start_khz,d,c.step_khz,0,max_khz);
    else if(field==1)c.stop_khz=adjust(c.stop_khz,d,c.step_khz,0,max_khz);
    else if(field==8){if(valid(c))edit(c,field,d);}
    else {
        Channel controls=c;
        controls.start_khz=0;controls.stop_khz=min_span;
        edit(controls,field,d);
        controls.start_khz=c.start_khz;controls.stop_khz=c.stop_khz;
        c=controls;
    }
}
inline bool same_settings(const Channel& a,const Channel& b){
    return a.start_khz==b.start_khz&&a.stop_khz==b.stop_khz&&
        a.lna==b.lna&&a.vga==b.vga&&a.amp==b.amp&&a.hann==b.hann&&
        a.average==b.average&&a.depth==b.depth;
}
}
