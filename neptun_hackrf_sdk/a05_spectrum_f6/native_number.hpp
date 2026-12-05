// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_a05 {
// Convert an existing unsigned decimal digit sequence to MHz / integer
// magnitude with six fractional digits. No leading/trailing fractional zeros.
// Caller supplies a 10-digit decimal representation via the common Line.
inline unsigned decimal_to_mhz(const char* digits,unsigned count,char* out){
    if(!count||count>10)return 0;
    unsigned whole=count>6?count-6:0;
    unsigned end=count;
    while(end>whole&&digits[end-1]=='0')--end;
    unsigned pos=0;
    if(!whole)out[pos++]='0';
    else for(unsigned i=0;i<whole;++i)out[pos++]=digits[i];
    if(end>whole){
        out[pos++]='.';
        for(unsigned i=count;i<6;++i)out[pos++]='0';
        for(unsigned i=whole;i<end;++i)out[pos++]=digits[i];
    }
    return pos;
}

// Same fixed-point contract as F5-F5: four MHz digits, six fractional
// digits; gains and integer fields are checked separately by the caller.
inline int64_t parse_native_number(const char* s,unsigned n){
    if(!n||n>11)return -1;
    uint64_t v=0;unsigned whole=0,frac=0;bool dot=false;
    for(unsigned i=0;i<n;++i){
        const char c=s[i];
        if(c=='.'){if(dot)return -1;dot=true;continue;}
        if(c<'0'||c>'9')return -1;
        if(dot){if(++frac>6)return -1;}else if(++whole>4)return -1;
        v=v*10u+unsigned(c-'0');
    }
    if(!whole&&!frac)return -1;
    while(frac++<6)v*=10u;
    return int64_t(v);
}
}
