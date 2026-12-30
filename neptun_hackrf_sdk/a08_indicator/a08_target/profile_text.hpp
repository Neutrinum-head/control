// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <limits>
#include <string_view>
#if !defined(NEPTUN_RF_CAL_ROLE)
#include <cstring>
#endif
namespace neptun_indicator::profiles {
struct HzText {char data[20];};
#if defined(__ARM_ARCH_6M__)
#define NEPTUN_TEXT_SHARED __attribute__((noipa))
#else
#define NEPTUN_TEXT_SHARED
#endif
#if !defined(NEPTUN_RF_CAL_ROLE)
// Common exact uint32 decimal kernel. Caller supplies room for at most
// ten digits; returns the next byte without writing a terminator.
NEPTUN_TEXT_SHARED inline char* append_u32(char* out,uint32_t value){
    char reverse[10];char* p=reverse+10;
    do{const uint32_t q=value/10u;*--p=char('0'+value-q*10u);value=q;}while(value);
    const auto n=reverse+10-p;std::memcpy(out,p,n);return out+n;
}
#endif
NEPTUN_TEXT_SHARED inline bool parse_hz(std::string_view text,int64_t& out){
    if(text.empty())return false;
    int64_t x=0;
    for(char c:text){
        if(c<'0'||c>'9')return false;
        const unsigned d=unsigned(c-'0');
        constexpr int64_t limit=std::numeric_limits<int64_t>::max()/10;
        if(x>limit||(x==limit&&d>unsigned(std::numeric_limits<int64_t>::max()%10)))return false;
        x=x*10+d;
    }
    out=x;return true;
}
// Exact division by ten for the complete unsigned 64-bit domain.
// Base 2^16: (remainder << 16) | limb is at most 655359.
// Reuse 32-bit division, not the wide division helper.
NEPTUN_TEXT_SHARED inline uint64_t div10_wide(uint64_t value,unsigned& remainder){
    uint64_t quotient=0;
    uint32_t r=0;
    for(unsigned i=0;i<4;++i){
        const uint32_t word=(r<<16)|uint32_t(value>>48);
        const uint32_t q=word/10u;
        r=word-q*10u;
        quotient=(quotient<<16)|q;
        value<<=16;
    }
    remainder=r;return quotient;
}
NEPTUN_TEXT_SHARED inline HzText format_hz(int64_t hz){
    HzText out;
    for(unsigned i=0;i<20;++i)static_cast<volatile char&>(out.data[i])=0;
    if(hz<0)return out;
    char reverse[19];
    unsigned n=0;
    while(uint64_t(hz)>UINT32_MAX){
#if defined(NEPTUN_A09_COMPACT_TEXT)
        unsigned remainder;
        hz=int64_t(div10_wide(uint64_t(hz),remainder));
        reverse[n++]=char('0'+remainder);
#else
        const int64_t q=hz/10;reverse[n++]=char('0'+(hz-q*10));hz=q;
#endif
    }
    uint32_t u=uint32_t(hz);
    do{const uint32_t q=u/10;reverse[n++]=char('0'+(u-q*10));u=q;}while(u);
    for(unsigned i=0;i<n;++i)out.data[i]=reverse[n-1-i];
    return out;
}
// Native menu frequency and unsigned diagnostic display domains are
// 0..7 GHz and uint32 respectively. In that domain the high word is
// at most one. 2^32 = 10*429496729 + 6, so the first quotient fits
// uint32_t without a software wide-divide call. The generic full-domain
// formatter above remains the host oracle; invalid native inputs reject.
#if defined(NEPTUN_RF_CAL_ROLE)
// Keep the previously qualified RF-CAL numeric implementation isolated.
NEPTUN_TEXT_SHARED inline HzText format_rf_hz(int64_t hz){
    HzText out{};
    if(hz<0||uint64_t(hz)>7000000000ULL)return out;
    uint32_t u=uint32_t(hz);
    char reverse[10];unsigned n=0;
    if(uint64_t(hz)>>32){
        uint32_t q=u/10u,r=u-q*10u+6u;
        q+=429496729u;
        if(r>=10u){r-=10u;++q;}
        reverse[n++]=char('0'+r);u=q;
    }
    do{const uint32_t q=u/10u;reverse[n++]=char('0'+u-q*10u);u=q;}while(u);
    for(unsigned i=0;i<n;++i)out.data[i]=reverse[n-1-i];
    return out;
}
#else
// Caller supplies space for ten digits; invalid input writes nothing.
NEPTUN_TEXT_SHARED inline char* append_rf_hz(char* out,int64_t hz){
    if(hz<0||uint64_t(hz)>7000000000ULL)return out;
    const uint32_t u=uint32_t(hz);
    if(uint64_t(hz)>>32){
        uint32_t q=u/10u,r=u-q*10u+6u;
        q+=429496729u;
        if(r>=10u){r-=10u;++q;}
        out=append_u32(out,q);*out++=char('0'+r);return out;
    }
    return append_u32(out,u);
}
NEPTUN_TEXT_SHARED inline HzText format_rf_hz(int64_t hz){
    HzText out{};append_rf_hz(out.data,hz);return out;
}
#endif
#undef NEPTUN_TEXT_SHARED
}
