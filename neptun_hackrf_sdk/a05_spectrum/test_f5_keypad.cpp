// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <iostream>
#include "channel_config.hpp"
#include "../neptun_core/frequency_range.hpp"
#include "spectrum_controls.hpp"
#include "keypad_entry.hpp"
int main(){
    using namespace neptun_a05;
    KeypadEntry e;
    for(int64_t v:{0LL,1LL,500LL,1000LL,1000000LL,100000000LL,7100000000LL,9999999999LL}){
        assert(e.prefill(v)&&e.hz()==v&&e.fresh);e.key(13);assert(e.action==1&&e.hz()==v);
    }
    assert(!e.prefill(-1)&&!e.length);
    assert(!e.prefill(10000000000LL)&&!e.length);
    e.prefill(100000000);e.key(1);assert(e.hz()==2000000&&!e.fresh);
    e.key(9);e.key(0);assert(e.hz()==2100000);
    e.prefill(123456789);e.key(11);assert(e.hz()==123456780);
    e.prefill(100000000);e.key(14);assert(e.action==2);
    e.prefill(100000000);e.key(12);assert(!e.length&&!e.fresh);
    for(unsigned i=0;i<15;++i){
        const int x=int(i%3)*77,y=48+int(i/3)*38;
        assert(KeypadEntry::hit(x,y)==i);
        assert(KeypadEntry::hit(x+75,y+33)==i);
        assert(KeypadEntry::hit(x+76,y)==15);
        assert(KeypadEntry::hit(x,y+34)==15);
    }
    assert(KeypadEntry::hit(-1,48)==15&&KeypadEntry::hit(0,47)==15);
    assert(KeypadEntry::hit(231,48)==15&&KeypadEntry::hit(0,238)==15);
    bool seen[field_count]{};
    for(unsigned n=0;n<quick_count;++n){const auto f=quick_field_at(n);assert(f<field_count&&quick_field(f)&&!seen[f]);seen[f]=true;}
    for(unsigned n=0;n<setup_count;++n){const auto f=setup_field(n);assert(f<field_count&&!quick_field(f)&&!seen[f]);seen[f]=true;}
    for(unsigned i=0;i<field_count;++i)assert(seen[i]==(i<20));
    assert(quick_field_at(quick_count)==field_count&&setup_field(setup_count)==field_count);
    std::cout<<"F5_KEYPAD_FIELD_OWNERSHIP_HOST_PASS\n";
}
