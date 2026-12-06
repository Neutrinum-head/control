// SPDX-License-Identifier: GPL-2.0-or-later
#include "local_format.hpp"
#include "visual_peak.hpp"
#include <cstring>
#include <cstdlib>
#include <cstdio>
int main(){
    for(int i=-32768;i<=32767;++i){
        char out[8];
        const auto code=static_cast<neptun_indicator::presentation::Db10>(i);
        neptun_indicator::local_format::decimal(code,out);
        auto reference=neptun_indicator::numeric::format(code);
        if(std::memcmp(out,reference.data,sizeof out))return EXIT_FAILURE;
    }
    using neptun_indicator::visual_peak::Pair;
    Pair a{},b{};
    a.avg.observe(60,1000);a.act.observe(20,1000);b.act.observe(10,1000);
    a.avg.observe(30,1200);
    if(a.packed(1500)!=(60|(20<<8))||a.avg.value(1549)!=60||
       a.avg.value(1550)!=59||a.avg.value(4500)!=0||b.act.value(1500)!=10)return EXIT_FAILURE;
    a.avg.observe(61,1500);
    if(a.avg.value(1550)!=59)return EXIT_FAILURE;
    a.avg.observe(60,1550);
    if(a.avg.value(2050)!=60)return EXIT_FAILURE;
    a.reset();if(a.packed(2050))return EXIT_FAILURE;
    a.avg.observe(5,UINT32_MAX-249u);
    if(a.avg.value(250u)!=5||a.avg.value(300u)!=4)return EXIT_FAILURE;
    std::puts("A08_VISUAL_PEAK_HOST_PASS");
    std::puts("A08_LOCAL_FORMAT_HOST_PASS 65536");
}
