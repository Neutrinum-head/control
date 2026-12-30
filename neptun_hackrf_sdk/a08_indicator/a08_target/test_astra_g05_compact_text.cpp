// SPDX-License-Identifier: GPL-2.0-or-later
// Pure display text regression. No receiver, hardware, timing or measurement.
#include "local_format.hpp"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
namespace lf=neptun_indicator::local_format;
namespace pv=neptun_indicator::presentation;
struct TextBox {
    uint32_t before;
    char text[8];
    uint32_t after;
};
int main(){
    unsigned cases=0;
    for(int raw=-32768;raw<=32767;++raw){
        const auto code=static_cast<pv::Db10>(raw);
        char expected[8]{};
        if(code==pv::unavailable)std::memcpy(expected,"----",4);
        else if(code==pv::zero_power)std::memcpy(expected,"ZERO",4);
        else if(code==pv::below_range)std::memcpy(expected,"LOW",3);
        else if(code==pv::above_range)std::memcpy(expected,"HIGH",4);
        else{
            const auto magnitude=raw<0?-raw:raw;
            const int count=std::snprintf(expected,sizeof expected,"%s%d.%d",raw<0?"-":"",magnitude/10,magnitude%10);
            assert(count>=3&&count<=7);
        }
        const auto old=neptun_indicator::numeric::format(code);
        assert(std::memcmp(expected,old.data,8)==0);
        for(unsigned poison:{0u,0x55u,0xffu}){
            TextBox box{0x11223344u,{},0xfedcba98u};
            std::memset(box.text,int(poison),sizeof box.text);
            lf::decimal(code,box.text);
            assert(box.before==0x11223344u&&box.after==0xfedcba98u);
            assert(std::memcmp(box.text,expected,sizeof box.text)==0);
            ++cases;
        }
    }
    std::printf("G05_COMPACT_TEXT_EXACT_PASS %u poisoned inputs; all 8 bytes and canaries\n",cases);
}
