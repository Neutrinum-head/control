// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
#include "micro_kernels.hpp"
namespace neptun_config {
constexpr uint32_t max_khz=7100000u,min_span=1u,max_span=20000u;
struct Channel {
    uint32_t start_khz,stop_khz,step_khz;
    uint8_t lna,vga,amp,hann,average,depth,fft_shift;
    // Preserve F6 scalar initialization, preventing anonymous .rodata.
    __attribute__((noipa)) Channel(){
        volatile Channel* self=this;
        self->start_khz=89000;self->stop_khz=109000;self->step_khz=1000;
        self->lna=16;self->vga=16;self->amp=0;self->hann=0;self->average=1;self->depth=80;self->fft_shift=0;
    }
};
// Copy only seven verified contiguous uint8 control fields, not padding.
static_assert(__builtin_offsetof(Channel,vga)==__builtin_offsetof(Channel,lna)+1 &&
    __builtin_offsetof(Channel,amp)==__builtin_offsetof(Channel,lna)+2 &&
    __builtin_offsetof(Channel,hann)==__builtin_offsetof(Channel,lna)+3 &&
    __builtin_offsetof(Channel,average)==__builtin_offsetof(Channel,lna)+4 &&
    __builtin_offsetof(Channel,depth)==__builtin_offsetof(Channel,lna)+5 &&
    __builtin_offsetof(Channel,fft_shift)==__builtin_offsetof(Channel,lna)+6,"control byte extent");
__attribute__((noipa)) inline void write_controls(uint8_t* out,const Channel& c){
    __builtin_memcpy(out,reinterpret_cast<const uint8_t*>(&c)+__builtin_offsetof(Channel,lna),7);
}
__attribute__((noipa)) inline void read_controls(Channel& c,const uint8_t* in){
    __builtin_memcpy(reinterpret_cast<uint8_t*>(&c)+__builtin_offsetof(Channel,lna),in,7);
}
// Actual local Grid uses its exact kHz method; archived generic host type
// retains the original API and an explicit differential test covers both.
template<class G> inline auto configure_grid(G& g,uint32_t lo,uint32_t hi,
    uint32_t fs,unsigned fft,uint32_t width,int)->decltype(g.configure_praline(lo,hi,fs,fft,width)){
    return g.configure_praline(lo,hi,fs,fft,width);
}
template<class G> inline bool configure_grid(G& g,uint32_t lo,uint32_t hi,
    uint32_t fs,unsigned fft,uint32_t width,long){
    return g.configure(int64_t(lo)*1000,int64_t(hi)*1000,int64_t(max_khz)*1000,fs,fft,width);
}
inline bool valid_step(uint32_t n){
    return n==1||n==10||n==100||n==1000||n==10000||n==100000||n==1000000;
}
__attribute__((noipa)) inline bool valid_controls(const Channel& c){
    return valid_step(c.step_khz)&&
        c.lna<=40&&c.lna%8==0&&c.vga<=62&&c.vga%2==0&&c.amp<=1&&c.hann<=2&&c.fft_shift<=3&&c.average<=8u&&
        (c.average==1||c.average==2||c.average==4||c.average==8)&&
        (c.depth==40||c.depth==60||c.depth==80);
}
constexpr uint32_t max_request_span=max_khz;
__attribute__((noipa)) inline bool valid_request(const Channel& c){
    return c.stop_khz<=max_khz&&c.stop_khz>c.start_khz&&
        c.stop_khz-c.start_khz>=min_span&&c.stop_khz-c.start_khz<=max_request_span&&valid_controls(c);
}
inline bool valid(const Channel& c){return valid_request(c)&&c.stop_khz-c.start_khz<=max_span;}
inline bool wide(const Channel& c){return c.stop_khz>c.start_khz&&c.stop_khz-c.start_khz>max_span;}
__attribute__((noipa)) inline int64_t center(const Channel& c){return neptun_mk::khz_hz(c.start_khz+c.stop_khz)/2;}
inline unsigned fft_size(const Channel& c){return 256u<<c.fft_shift;}
// Pinned PRALINE ClockManager uses the stock FPGA FIR decimator (up to x32).
// Restrict output rates to >=1.25 MS/s so the AFE remains at 40 MS/s.
// For narrow requests use at most half the complex output bandwidth.
__attribute__((noipa)) inline unsigned rate_shift(const Channel& c){
    if(c.stop_khz<=c.start_khz)return 0;
    const unsigned span=c.stop_khz-c.start_khz;
    unsigned shift=0;
    while(shift<4&&span<=(5000u>>shift))++shift;
    return shift;
}
inline uint32_t sample_rate(const Channel& c){return 20000000u>>rate_shift(c);}
// Legacy rate functions stay unchanged for old files. Hybrid rates are rational.
constexpr uint32_t hybrid_rx_rate=2500000u;
__attribute__((noipa)) inline unsigned narrow_shift(const Channel& c){
    if(c.stop_khz<=c.start_khz)return 0;
    const unsigned span=c.stop_khz-c.start_khz;
    if(span>625u)return 0;
    unsigned s=1;
    while(s<9u&&span<=(1250u>>(s+1u)))++s;
    return s;
}
inline uint32_t physical_rate(const Channel& c,unsigned s){return s?hybrid_rx_rate:sample_rate(c);}
inline bool valid_hybrid(const Channel& c,unsigned s){return s&&s==narrow_shift(c);}
inline uint32_t step_units16(unsigned fft_shift,unsigned s){
    return (hybrid_rx_rate<<7u)>>(fft_shift+s);
}
inline int64_t hybrid_offset_units(const Channel& c,unsigned k,unsigned s){
    return neptun_mk::hybrid_coordinate(int64_t(k)-int64_t(fft_size(c)/2u),step_units16(c.fft_shift,s));
}
inline uint32_t deadline_ms(const Channel& c,unsigned s){
    if(!s)return 3000u;
    const uint32_t raw=(fft_size(c)+62u)<<s;
    const uint32_t padded=(raw+2047u)&~2047u;
    const uint32_t ms=(padded+2499u)/2500u;
    return 3000u+c.average*(2u*ms+100u);
}
// PRALINE wide LIVE uses the stock analyzer's middle 3/4 of the complex band.
// Keep full-bin CSV v6 geometry at 10 MHz and the qualified narrow path intact.
inline bool fast_wide(const Channel& c,bool recording){return wide(c)&&!recording;}
inline uint32_t sweep_width(const Channel& c,bool recording){
    return wide(c)?(recording?10000000u:15000000u):sample_rate(c);
}
// System time is a 1 kHz uint32 counter on both pinned cores.
struct SweepStats {
    uint32_t last{0},shown{0},history[4]{};
    unsigned next{0},count{0};bool seeded{false};
    void reset(){next=0;count=0;seeded=false;}
    uint32_t complete(uint32_t now){
        if(!seeded){seeded=true;last=shown=now;return 0;}
        const uint32_t elapsed=now-last;last=now;
        if(!elapsed||elapsed>600000u){reset();return 0;}
        history[next]=elapsed;next=(next+1u)&3u;if(count<4)++count;
        if(count!=4||now-shown<250u)return 0;
        shown=now;return (history[0]+history[1]+history[2]+history[3]+2u)/4u;
    }
};
inline uint32_t bin_millihz(const Channel& c,unsigned s=0){return 78125000u>>(c.fft_shift+(s?3u+s:rate_shift(c)));}
inline int32_t offset_hz(const Channel& c,unsigned i){
    return int32_t((i*156250u+78125u-(10000000u>>(8u+c.fft_shift)))>>rate_shift(c))-int32_t(sample_rate(c)/2);
}
__attribute__((noipa)) inline int32_t bin_offset(const Channel& c,unsigned k){
    const int32_t d=int32_t(k)-int32_t(fft_size(c)/2);
    const unsigned abs_d=unsigned(d<0?-int64_t(d):d);
    const unsigned shift=1u+c.fft_shift+rate_shift(c);
    const int32_t hz=abs_d<=1024u&&c.fft_shift<=3?int32_t((abs_d*156250u+(1u<<(shift-1)))>>shift):
        int32_t((uint64_t(abs_d)*sample_rate(c)+fft_size(c)/2u)>>(8u+c.fft_shift));
    return d<0?-hz:hz;
}
__attribute__((noipa)) inline int64_t bin_hz(const Channel& c,unsigned k){return center(c)+bin_offset(c,k);}
inline int32_t bin_relative(const Channel& c,unsigned k){
    return int32_t((c.stop_khz-c.start_khz)*500u)+bin_offset(c,k);
}
__attribute__((noipa)) inline bool bin_included(const Channel& c,unsigned k){
    const int32_t d=bin_relative(c,k);
    return k<fft_size(c)&&d>=0&&uint32_t(d)<(c.stop_khz-c.start_khz)*1000u;
}
// One geometry result for CSV and CAL. Legacy rounding and half-open
// inclusion are unchanged; hybrid uses exact sub-Hz coordinates.
__attribute__((noipa)) inline int64_t measured_bin(const Channel& c,unsigned k,unsigned s,bool& inside){
    if(!s){
        const int32_t offset=bin_offset(c,k);
        const int32_t rel=int32_t((c.stop_khz-c.start_khz)*500u)+offset;
        inside=k<fft_size(c)&&rel>=0&&uint32_t(rel)<(c.stop_khz-c.start_khz)*1000u;
        return center(c)+offset;
    }
    const int64_t offset=hybrid_offset_units(c,k,s);
    const int64_t half=int64_t(c.stop_khz-c.start_khz)*1024000;
    const int64_t rel=half+offset;
    inside=k<fft_size(c)&&rel>=0&&rel<2*half;
    const int64_t f=center(c)*2048+offset;
    return f<0?-((-f+1024)>>11):(f+1024)>>11;
}
inline bool measured_bin_included(const Channel& c,unsigned k,unsigned s){
    bool inside;measured_bin(c,k,s,inside);return inside;
}
inline int64_t measured_bin_hz(const Channel& c,unsigned k,unsigned s){
    bool inside;return measured_bin(c,k,s,inside);
}
inline uint32_t bin_khz(const Channel& c,unsigned k){
    return c.start_khz+uint32_t((bin_relative(c,k)+500)/1000);
}
inline int64_t bar_hz(const Channel& c,unsigned i){return center(c)+offset_hz(c,i);}
inline int32_t relative_hz(const Channel& c,unsigned i){
    return int32_t((c.stop_khz-c.start_khz)*500u)+offset_hz(c,i);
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
__attribute__((noipa)) inline uint32_t enbw_millihz(const Channel& c,unsigned s=0){
    const uint32_t base=c.hann==0?78125000u:c.hann==1?117187500u:294550469u;
    return base>>(c.fft_shift+(s?3u+s:rate_shift(c)));
}
inline unsigned adjust(unsigned n,int d,unsigned step,unsigned lo,unsigned hi){
    if(d>0)return step>hi-n?hi:n+step;
    return step>n-lo?lo:n-step;
}
__attribute__((noipa)) inline void edit_controls(Channel& c,unsigned field,int d){
    if(field==2)c.lna=adjust(c.lna,d,8,0,40);
    else if(field==3)c.vga=adjust(c.vga,d,2,0,62);
    else if(field==4)c.amp^=1u;
    else if(field==5)c.hann=(c.hann+(d>0?1u:2u))%3u;
    else if(field==6)c.average=d>0?(c.average<8?c.average*2:8):(c.average>1?c.average/2:1);
    else if(field==7)c.depth=adjust(c.depth,d,20,40,80);
    else if(field==9)c.step_khz=d>0?(c.step_khz<1000000u?c.step_khz*10u:1u):(c.step_khz>1?c.step_khz/10u:1000000u);
    else if(field==10)c.fft_shift=(c.fft_shift+(d>0?1u:3u))%4u;
}
__attribute__((noipa)) inline void move_span(Channel& c,int d){
    const uint32_t span=c.stop_khz-c.start_khz;
    c.start_khz=adjust(c.start_khz,d,c.step_khz,0,max_khz-span);
    c.stop_khz=c.start_khz+span;
}
__attribute__((noipa)) inline void edit(Channel& c,unsigned field,int d){
    if(!valid(c))return;
    if(field==0){
        const uint32_t lo=c.stop_khz>max_span?c.stop_khz-max_span:0;
        c.start_khz=adjust(c.start_khz,d,c.step_khz,lo,c.stop_khz-min_span);
    }else if(field==1){
        const uint32_t hi=c.start_khz+max_span<max_khz?c.start_khz+max_span:max_khz;
        c.stop_khz=adjust(c.stop_khz,d,c.step_khz,c.start_khz+min_span,hi);
    }else if(field==8)move_span(c,d);
    else edit_controls(c,field,d);
}
__attribute__((noipa)) inline void edit_draft(Channel& c,unsigned field,int d){
    if(field==0)c.start_khz=adjust(c.start_khz,d,c.step_khz,0,max_khz);
    else if(field==1)c.stop_khz=adjust(c.stop_khz,d,c.step_khz,0,max_khz);
    else if(field==8){if(valid_request(c))move_span(c,d);}
    else if(valid_controls(c))edit_controls(c,field,d);
}
__attribute__((noipa)) inline bool same_settings(const Channel& a,const Channel& b){
    return a.start_khz==b.start_khz&&a.stop_khz==b.stop_khz&&
        __builtin_memcmp(reinterpret_cast<const uint8_t*>(&a)+__builtin_offsetof(Channel,lna),
                        reinterpret_cast<const uint8_t*>(&b)+__builtin_offsetof(Channel,lna),7)==0;
}
}
