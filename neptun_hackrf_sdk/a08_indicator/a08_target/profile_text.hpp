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
        const int64_t d=c-'0';
        if(x>(std::numeric_limits<int64_t>::max()-d)/10)return false;
        x=x*10+d;
    }
    out=x;return true;
}
NEPTUN_TEXT_SHARED inline HzText format_hz(int64_t hz){
    HzText out;
    for(unsigned i=0;i<20;++i)static_cast<volatile char&>(out.data[i])=0;
    if(hz<0)return out;
    char reverse[19];
    unsigned n=0;
    do{reverse[n++]=char('0'+hz%10);hz/=10;}while(hz);
    for(unsigned i=0;i<n;++i)out.data[i]=reverse[n-1-i];
    return out;
}
#undef NEPTUN_TEXT_SHARED
}
