// SPDX-License-Identifier: GPL-2.0-or-later
#include "local_format.hpp"
#include "visual_peak.hpp"
#include "gain_step.hpp"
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
    namespace g=neptun_indicator::gain_step;
    unsigned cases=0;
    for(unsigned l=0;l<=40;l+=8)for(unsigned v=0;v<=62;v+=2){
        unsigned previous=0;
        const unsigned limit=(l+v+7)/8;
        for(unsigned a=0;a<=limit;++a){
            const auto applied=g::applied(l,v,a);
            const auto nominal=g::attenuation(l,v,a);
            if(applied.lna>l||applied.vga>v||applied.lna%8||applied.vga%2||
               l+v-applied.lna-applied.vga!=nominal||nominal<previous||
               g::adjust(l,v,a,true)!=(a<limit?a+1:a)||
               g::adjust(l,v,a,false)!=(a?a-1:0))return EXIT_FAILURE;
            previous=nominal;++cases;
        }
        if(previous!=l+v)return EXIT_FAILURE;
    }
    std::printf("A08_GAIN_STEP_HOST_PASS cases=%u\n",cases);
    std::puts("A08_VISUAL_PEAK_HOST_PASS");
    std::puts("A08_LOCAL_FORMAT_HOST_PASS 65536");
}
