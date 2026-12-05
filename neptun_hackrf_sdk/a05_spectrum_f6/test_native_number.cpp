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
    assert(parse_native_number(out,len)==int64_t(v));
 }
 std::cout<<"F6 NATIVE NUMBER EXACT AND FORMAT EQUIVALENCE HOST PASS\n";
}
