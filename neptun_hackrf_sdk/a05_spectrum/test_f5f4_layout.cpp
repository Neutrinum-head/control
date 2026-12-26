// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <cstring>
#include <iostream>
#include "channel_config.hpp"
#include "../neptun_core/frequency_range.hpp"
#include "spectrum_controls.hpp"
#include "keypad_entry.hpp"
int main(){
    using namespace neptun_a05;
    for(unsigned i=0;i<10;++i){
        const int x=int(i%2)*116,y=i<4?int(i/2)*16:228+int((i-4)/2)*16;
        assert(quick_hit(x,y)==i&&quick_hit(x+115,y+15)==i);
        const auto label=quick_label(i);assert(label[std::strlen(label)-1]==':');
        KeypadEntry n;
        for(int64_t hz:{0LL,1LL,7100000000LL,7099999500LL}){
            if(i<4&&i!=2&&hz%1000)continue;
            if(i==2&&hz%500)continue;
            if(i==4&&hz>1000000000LL)continue;
            if(i>=5&&i<=7&&hz>80000000LL)continue;
            assert(n.prefill(hz));
            assert(std::strlen(label)+n.length<=14);
        }
    }
    assert(quick_hit(-1,0)==10&&quick_hit(232,0)==10&&quick_hit(0,32)==10);
    assert(quick_hit(0,227)==10&&quick_hit(0,276)==10);
    std::cout<<"F5F4_QUICK_LAYOUT_HOST_PASS\n";
}
