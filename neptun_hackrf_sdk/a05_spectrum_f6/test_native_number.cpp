// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <cstring>
#include <iostream>
#include <string>
#include "native_number.hpp"
#include "../a05_spectrum/keypad_entry.hpp"
int main(){
 using namespace neptun_a05;
 for(int64_t hz:{0LL,1LL,99LL,100LL,1000LL,100000001LL,7100000000LL,9999999999LL}){
    KeypadEntry e;assert(e.prefill(hz));assert(parse_native_number(e.chars,e.length)==hz);
 }
 for(const char* s:{"","-1","1.2.3","12345","0.0000001","1e3"," 1","."})
    assert(parse_native_number(s,unsigned(std::strlen(s)))==-1);
 assert(parse_native_number(".000001",7)==1);
 assert(parse_native_number("2048",4)==2048000000LL);
 // Differential test against the legacy formatter, including the entire
 // sub-MHz range on a deterministic stride and GHz/marker boundaries.
 uint64_t state=1234567;
 for(unsigned i=0;i<20000;++i){
    state=(state*1664525u+1013904223u)%10000000000ULL;
    const auto v=i<1000?uint64_t(i):state;
    const auto dec=std::to_string(v);char out[11];
    const unsigned len=decimal_to_mhz(dec.data(),unsigned(dec.size()),out);
    KeypadEntry e;assert(e.prefill(int64_t(v)));
    assert(len==e.length&&!std::memcmp(out,e.chars,len));
    char compact[11];assert(format_native_number(int64_t(v),compact)==len&&!std::memcmp(compact,out,len));
    assert(parse_native_number(out,len)==int64_t(v));
 }
 // Independent prior lexical implementation, including malformed input.
 auto reference=[](const char* s,unsigned n)->int64_t{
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
 };
 uint32_t seed=0x83b92c17u;
 for(unsigned i=0;i<100000;++i){
    char input[13];seed=seed*1664525u+1013904223u;
    const unsigned n=seed%13u;
    for(unsigned j=0;j<n;++j){seed=seed*1664525u+1013904223u;input[j]="0123456789. X"[seed%13u];}
    assert(parse_native_number(input,n)==reference(input,n));
 }
 for(int64_t v=0;v<1000000;++v){
    const auto dec=std::to_string(v);char a[11],b[11];
    const unsigned n=decimal_to_mhz(dec.data(),unsigned(dec.size()),a);
    assert(format_native_number(v,b)==n&&!std::memcmp(a,b,n));
 }
 char invalid[11];assert(!format_native_number(-1,invalid)&&!format_native_number(10000000000LL,invalid));
 std::cout<<"F10F DIRECT FORMATTER EXACT PASS\n";
 std::cout<<"F10E KEYPAD LEXICAL DIFFERENTIAL PASS\n";
 std::cout<<"F6 NATIVE NUMBER EXACT AND FORMAT EQUIVALENCE HOST PASS\n";
}
