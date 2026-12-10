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

// Exact compact formatter. Ten decimal digits cover the entire keypad
// domain; the residual after the billions digit fits uint32_t.
inline unsigned format_native_number(int64_t value,char* out){
    if(value<0||value>9999999999LL)return 0;
    unsigned billions=0;
    while(value>=1000000000LL){value-=1000000000LL;++billions;}
    char digits[10];digits[0]=char('0'+billions);
    uint32_t v=uint32_t(value);
    for(unsigned i=10;i>1;){const uint32_t q=v/10u;digits[--i]=char('0'+v-q*10u);v=q;}
    unsigned first=0;while(first<9&&digits[first]=='0')++first;
    return decimal_to_mhz(digits+first,10-first,out);
}

// Same fixed-point contract as F5-F5: four MHz digits, six fractional
// digits; gains and integer fields are checked separately by the caller.
inline int64_t parse_native_number(const char* s,unsigned n){
    if(!n||n>11)return -1;
    uint32_t integer=0,fraction=0;unsigned whole=0,frac=0;bool dot=false;
    for(unsigned i=0;i<n;++i){
        const char c=s[i];
        if(c=='.'){if(dot)return -1;dot=true;continue;}
        if(c<'0'||c>'9')return -1;
        const unsigned digit=unsigned(c-'0');
        if(dot){if(++frac>6)return -1;fraction=fraction*10u+digit;}
        else {if(++whole>4)return -1;integer=integer*10u+digit;}
    }
    if(!whole&&!frac)return -1;
    while(frac++<6)fraction*=10u;
    // integer<=9999: 9999*125000 fits uint32_t. Exact result < 1e10.
    return int64_t(uint64_t(integer*125000u)<<3)+fraction;
}
}
