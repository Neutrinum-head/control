// SPDX-License-Identifier: GPL-2.0-or-later
#include "meter_render.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
namespace met=neptun_indicator::meter_render;
namespace pv=neptun_indicator::presentation;
namespace lf=neptun_indicator::local_format;
static uint32_t rnd(){static uint32_t x=20261225u;x^=x<<13;x^=x>>17;return x^=x<<5;}
// G02 before compaction, independent reference.
static met::Frame old_frame(const pv::Row& r,bool fresh,uint16_t rails,uint32_t peaks,uint8_t guard){
    met::Frame f;
    f.available=fresh&&(r.flags&pv::Fresh)&&!rails;
    const auto primary=f.available&&(r.flags&pv::PrimaryBar)?r.primary_count:0u;
    auto secondary=f.available&&(r.flags&pv::SecondaryBar)?r.secondary_count:0u;
    if(secondary<=60&&(peaks&0x01000000u)&&f.available&&(r.flags&pv::SecondaryBar))
        secondary=(peaks>>16)&255u;
    if(primary>60||secondary>60)f.available=false;
    f.count[0]=f.available?uint8_t(primary):0;
    f.count[1]=f.available?uint8_t(secondary):0;
    f.db[0]=f.available?r.primary:pv::unavailable;
    f.db[1]=f.available?r.secondary:pv::unavailable;
    f.rails=rails;f.peaks=uint16_t(peaks);f.guard=guard;
    return f;
}
static unsigned reference_pixel(uint32_t row,unsigned k){
    const unsigned g=row>>24,p=(row>>8)&255u;
    if(g>=1&&g<=60&&k+1==g)return 4;
    if(p>=1&&p<=60&&(k+1==p||k+2==p))return 3;
    return (row&65536u) ? (k<uint8_t(row)?2:1) : 0;
}
static void frames(){
    uint64_t checks=0;
    constexpr uint32_t counts[]={0,1,59,60,61,255,UINT32_MAX};
    for(unsigned flags=0;flags<=255;++flags)for(auto a:counts)for(auto b:counts)
        for(unsigned flash=0;flash<2;++flash)for(unsigned flash_value:{0u,1u,30u,60u,61u,255u})
        for(unsigned rails:{0u,1u,65535u})for(bool fresh:{false,true}){
            pv::Row r{};r.flags=uint8_t(flags);r.primary_count=a;r.secondary_count=b;
            r.primary=int16_t(rnd());r.secondary=int16_t(rnd());
            const uint32_t peaks=(rnd()&65535u)|(flash_value<<16)|(flash<<24);
            const uint8_t guard=uint8_t(rnd());
            const auto expected=old_frame(r,fresh,uint16_t(rails),peaks,guard);
            const auto actual=met::display_frame(r,fresh,uint16_t(rails),peaks,guard);
            assert(met::equal(actual,expected));++checks;
        }
    std::printf("ASTRA_REPEAT_FRAME_EXACT_PASS %llu frames\n",static_cast<unsigned long long>(checks));
}
static uint64_t pixel_checks;
static unsigned check_span(uint32_t a,uint32_t b,bool full){
    const auto s=met::peak_span(a,b,full);
    const auto prior=met::changed_span(a,b,full);
    assert(s.first<=s.last&&s.last<=60);
    assert(s.last-s.first<=prior.last-prior.first);
    for(unsigned k=0;k<60;++k){
        const bool expected=full||reference_pixel(a,k)!=reference_pixel(b,k);
        const bool rendered=k>=s.first&&k<s.last&&(full||met::pixel_word(a,k)!=met::pixel_word(b,k));
        assert(expected==rendered);++pixel_checks;
    }
    return s.last-s.first;
}
static void spans(){
    for(unsigned p=0;p<=255;++p)for(unsigned q=0;q<=255;++q)
      for(unsigned count:{0u,1u,30u,60u})for(unsigned guard:{0u,1u,30u,60u,61u,255u})
      for(unsigned available=0;available<2;++available){
        const uint32_t rest=count|(available<<16)|(guard<<24);
        check_span(rest|(p<<8),rest|(q<<8),false);
      }
    for(unsigned i=0;i<100000;++i){
        const uint32_t a=rnd(),b=rnd();
        const auto x=(a&0xffffff00u)|(a%61);
        const auto y=(b&0xffffff00u)|(b%61);
        check_span(x,y,(i%257)==0);
    }
    const uint32_t a=30u|(42u<<8)|0x10000u|(60u<<24),b=30u|(41u<<8)|0x10000u|(60u<<24);
    assert(check_span(a,b,false)==3);
    assert(check_span(a,a,false)==0);
    assert(check_span(a,b,true)==60);
    std::printf("ASTRA_REPEAT_PEAK_SPAN_PASS %llu pixel decisions; example=3 of 60 cells\n",static_cast<unsigned long long>(pixel_checks));
}
// Independent exact padded visible string reference, including all sentinel codes.
static void reference_text(const met::Frame& f,unsigned j,char (&out)[8]){
    const auto code=f.available?f.db[j]:pv::unavailable;
    if(f.rails){
        if(!j)std::snprintf(out,sizeof out,"OVL");
        else std::snprintf(out,sizeof out,"%04u",unsigned(f.rails)%10000u);
    }else if(code==pv::zero_power)std::snprintf(out,sizeof out,"ZERO");
    else if(code==pv::below_range)std::snprintf(out,sizeof out,"LOW");
    else if(code==pv::above_range)std::snprintf(out,sizeof out,"HIGH");
    else if(code==pv::unavailable)std::snprintf(out,sizeof out,"----");
    else {
        const unsigned v=code<0?unsigned(-int32_t(code)):unsigned(code);
        const int n=std::snprintf(out,sizeof out,"%s%u.%u",code<0?"-":"",v/10,v%10);
        assert(n>0&&n<8);
    }
    const auto n=std::strlen(out);assert(n<=7);
    for(size_t i=n;i<7;++i)out[i]=' ';
    out[7]=0;
}
static void texts(){
    unsigned checks=0;
    for(unsigned v=0;v<=65535;++v){
        assert(lf::div10_u16(v)==v/10u);
        const auto code=int16_t(v<32768?v:int(v)-65536);
        for(unsigned j=0;j<2;++j)for(unsigned available=0;available<2;++available){
            met::Frame f{};f.db[j]=code;f.available=available;
            char a[8],b[8];met::text(f,j,a);reference_text(f,j,b);
            assert(std::memcmp(a,b,sizeof a)==0);++checks;
            f.rails=uint16_t(v);met::text(f,j,a);reference_text(f,j,b);
            assert(std::memcmp(a,b,sizeof a)==0);++checks;
        }
    }
    std::printf("ASTRA_REPEAT_TEXT_EXACT_PASS %u strings; DIV10_U16 65536 values\n",checks);
}
int main(){frames();spans();texts();}
