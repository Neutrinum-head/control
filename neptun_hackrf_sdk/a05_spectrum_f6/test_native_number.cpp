// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <cstring>
#include <iostream>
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
 std::cout<<"F6 NATIVE NUMBER EXACT HOST PASS\n";
}
