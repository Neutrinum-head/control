// SPDX-License-Identifier: GPL-2.0-or-later
#include "measurement.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
int main(){
    using namespace neptun_measure;
    unsigned checks=0;
    uint8_t b[count]{};
    Stats s{};
    assert(analyze(b,s)&&s.maximum==0&&s.median==0);++checks;
    for(unsigned i=0;i<count;++i){
        for(auto& v:b)v=10;
        b[i]=50;
        assert(analyze(b,s)&&s.peak==i&&s.maximum==50&&s.median==10);++checks;
        assert(s.left==(i<64?50u:10u)&&s.right==(i<64?10u:50u));++checks;
        const double f=89.0+(2.0*i+0.5)*20.0/256.0;
        const double err=nominal_tenth_mhz(i)/10.0-f;
        assert(err>=-0.050001&&err<=0.050001);++checks;
    }
    for(auto& v:b)v=10;
    b[70]=48;b[57]=20;
    assert(analyze(b,s)&&s.peak==70&&s.right==48&&s.left==20&&s.median==10);++checks;
    char peak[]="PK ~000.0M  -00dBFS";
    char med[]="89..109M MED  -00";
    char halves[]="L -00 R -00 D+00dB";
    format_peak(s,peak);format_median(s,med);format_halves(s,halves);
    assert(std::strcmp(peak,"PK ~100.0M  -32dBFS")==0);++checks;
    assert(std::strcmp(med,"89..109M MED  -70")==0);++checks;
    assert(std::strcmp(halves,"L -60 R -32 D+28dB")==0);++checks;
    b[70]=38;
    assert(analyze(b,s)&&s.maximum==38);++checks;
    format_peak(s,peak);assert(std::strcmp(peak,"PK ~100.0M  -42dBFS")==0);++checks;
    b[70]=20;b[57]=20;assert(analyze(b,s)&&s.peak==57);++checks;
    b[0]=80;assert(analyze(b,s)&&s.maximum==80);++checks;
    format_halves(s,halves);assert(std::strcmp(halves,"L~  0 R -60 D---dB")==0);++checks;
    for(auto& v:b)v=80;
    assert(analyze(b,s)&&s.median==80&&s.peak==0);++checks;
    for(unsigned i=0;i<count;++i)b[i]=i<64?5:60;
    assert(analyze(b,s)&&s.median==5&&s.peak==64);++checks;
    b[127]=81;assert(!analyze(b,s));++checks;
    std::printf("A04-F5 MEASUREMENT HOST PASS: %u checks\n",checks);
}
