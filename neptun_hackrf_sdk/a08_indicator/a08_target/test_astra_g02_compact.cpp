// SPDX-License-Identifier: GPL-2.0-or-later
#include "meter_render.hpp"
#include "profile_text.hpp"
#include <cassert>
#include <cstdio>
#include <string>
#include <string_view>
namespace met=neptun_indicator::meter_render;
namespace p=neptun_indicator::profiles;
// The native renderer consumes packed rows directly. Verify its actual
// pixel_word entry point, not just the older Frame adapter. Include invalid
// guard/peak values rejected by the renderer and both unavailable states.
static void pixels(){
    uint64_t checks=0;
    for(unsigned j=0;j<2;++j)
    for(unsigned guard=0;guard<256;++guard)
    for(unsigned peak=0;peak<256;++peak)
    for(unsigned count:{0u,1u,30u,59u,60u})
    for(unsigned avail=0;avail<2;++avail){
        met::Frame f{};
        f.count[j]=uint8_t(count);
        f.count[1-j]=17;
        f.guard=uint8_t(guard);
        f.peaks=uint16_t((peak<<(j*8))|(0xABu<<((1-j)*8)));
        f.available=avail!=0;
        const auto row=met::row_word(f,j);
        for(unsigned k=0;k<60;++k){
            unsigned expected;
            if(guard>=1&&guard<=60&&k+1==guard) expected=4;
            else if(peak&&peak<=60&&(k+1==peak||k+2==peak)) expected=3;
            else if(avail) expected=k<count?2:1;
            else expected=0;
            assert(met::pixel_word(row,k)==expected);
            ++checks;
        }
        auto old=f;old.count[j]=uint8_t(count==60?59:count+1);
        const auto before=met::row_word(old,j);
        const auto span=met::changed_span(row,before,false);
        assert(span.last-span.first==1&&span.first==(count==60?59:count));
        old=f;old.db[j]=123;
        const auto text_only=met::changed_span(row,met::row_word(old,j),false);
        assert(text_only.first==text_only.last);
    }
    std::printf("ASTRA_G02_PACKED_PIXEL_EXACT_PASS %llu cells\n",static_cast<unsigned long long>(checks));
}
static void frequency(){
    const int64_t edge[]={INT64_MIN,-1,0,1,9,10,99,100,4294967295LL,4294967296LL,6999999999LL,7000000000LL,7000000001LL,INT64_MAX};
    uint64_t checks=0;
    auto test=[&](int64_t hz){
        char canary[12];for(auto& c:canary)c='!';
        char* begin=canary+1;
        const char* end=p::append_rf_hz(begin,hz);
        const std::string_view value{begin,size_t(end-begin)};
        assert(value==p::format_rf_hz(hz).data);
        assert(canary[0]=='!'&&canary[11]=='!');
        assert(value==(hz<0||hz>7000000000LL?std::string{}:std::to_string(hz)));
        ++checks;
    };
    for(auto hz:edge)test(hz);
    uint64_t x=1;
    for(unsigned k=0;k<100000;++k){x=x*6364136223846793005ULL+1;test(int64_t(x%7000000001ULL));}
    std::printf("ASTRA_G02_FREQ_TEXT_EXACT_PASS %llu vectors\n",static_cast<unsigned long long>(checks));
}
int main(){pixels();frequency();}
