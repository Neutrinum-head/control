// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <limits>
#include <string_view>
namespace neptun_indicator::profiles {
struct HzText {char data[20];};
#if defined(__ARM_ARCH_6M__)
#define NEPTUN_TEXT_SHARED __attribute__((noipa))
#else
#define NEPTUN_TEXT_SHARED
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
#undef NEPTUN_TEXT_SHARED
}
