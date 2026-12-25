// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../a08_4c_f1/compact_numeric.hpp"
#if !defined(NEPTUN_RF_CAL_ROLE)
#include "profile_text.hpp"
#endif
namespace neptun_indicator::local_format {
namespace pv=neptun_indicator::presentation;
#if !defined(NEPTUN_RF_CAL_ROLE)
// Exact unsigned division by ten for every 16-bit value.
constexpr uint32_t div10_u16(uint32_t n){return (n*52429u)>>19;}
#endif
#if !defined(NEPTUN_RF_CAL_ROLE)
// Caller provides 22 bytes, or proves both values <=9999 for a 10-byte buffer.
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline void unsigned_pair(char* out,uint32_t a,uint32_t b){
    char* end=profiles::append_u32(out,a);*end++='/';
    *profiles::append_u32(end,b)=0;
}
#endif
// Measured COLLECT total and synchronous AUDIO subset, both in ms.
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline void timing_pair(uint32_t total,uint32_t audio,char (&out)[10]){
#if defined(NEPTUN_RF_CAL_ROLE)
    if(total>9999u||audio>total){out[0]='-';out[1]='-';out[2]='-';out[3]=0;return;}
    unsigned at=0;
    for(unsigned i=0;i<2;++i){
        uint32_t n=i?audio:total;
        char reversed[4];unsigned digits=0;
        do{const auto q=n/10u;reversed[digits++]=char('0'+n-q*10u);n=q;}while(n);
        while(digits)out[at++]=reversed[--digits];
        if(!i)out[at++]='/';
    }
    out[at]=0;
#else
    if(total>9999u||audio>total){out[0]='-';out[1]='-';out[2]='-';out[3]=0;return;}
    unsigned_pair(out,total,audio);
#endif
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline uint32_t isqrt(uint32_t n){
    uint32_t root=0,bit=1u<<30;
    while(bit>n)bit>>=2;
    while(bit){
        if(n>=root+bit){n-=root+bit;root=(root>>1)+bit;}
        else root>>=1;
        bit>>=2;
    }
    return root;
}
// Validated raw ADC power only; this is display, not measurement or DSP.
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline int16_t adc_db10_counts(uint32_t power,bool rms){
    if(power>(rms?2048u*32768u:32768u))return pv::unavailable;
    const uint32_t scaled=rms?(power>>7)*25u+((power&127u)*25u>>7):power*400u;
    return int16_t((isqrt(scaled)+1u)/2u);
}
// Bytewise initialization prevents an anonymous aggregate constant template.
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline void decimal(pv::Db10 code,char (&out)[8]){
    for(unsigned i=0;i<8;++i)static_cast<volatile char&>(out[i])=0;
    if(!pv::finite(code)){
        const char* s=code==pv::zero_power?"ZERO":code==pv::below_range?"LOW":code==pv::above_range?"HIGH":"----";
        for(unsigned i=0;s[i];++i)out[i]=s[i];
        return;
    }
#if defined(NEPTUN_RF_CAL_ROLE)
    int32_t n=code;unsigned k=0;
    if(n<0){out[k++]='-';n=-n;}
    uint32_t whole=uint32_t(n)/10u;
    char reversed[4];unsigned digits=0;
    do {reversed[digits++]=char('0'+whole%10u);whole/=10u;}while(whole);
    while(digits)out[k++]=reversed[--digits];
    out[k++]='.';out[k++]=char('0'+uint32_t(n)%10u);
#else
    int32_t n=code;char* end=out;
    if(n<0){*end++='-';n=-n;}
    const uint32_t u=uint32_t(n),whole=div10_u16(u);
    end=profiles::append_u32(end,whole);
    *end++='.';*end=char('0'+u-whole*10u);
#endif
}
}
