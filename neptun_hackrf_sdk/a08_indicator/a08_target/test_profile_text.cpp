// SPDX-License-Identifier: GPL-2.0-or-later
#include "profile_text.hpp"
#include <iostream>
#include <cstdlib>
#include <string>
namespace p=neptun_indicator::profiles;
static unsigned checks=0;
static void check(bool b){++checks;if(!b){std::cerr<<"FAIL "<<checks<<"\n";std::exit(1);}}
int main(){
    for(int64_t x:{int64_t(0),int64_t(1),int64_t(999999),int64_t(UINT32_MAX),int64_t(UINT32_MAX)+1,int64_t(6000000001LL),int64_t(7000000000LL),INT64_MAX}){
        int64_t y=-1;const auto s=p::format_hz(x);check(std::string(s.data)==std::to_string(x));check(p::parse_hz(s.data,y)&&x==y);
    }
    // Full uint64 domain, exact quotient and remainder, every binary
    // boundary with its immediate neighbours.
    for(unsigned bit=0;bit<64;++bit){
        const uint64_t b=uint64_t(1)<<bit;
        for(uint64_t v:{b-1,b,b+1,UINT64_MAX-b}){
            unsigned r=99;check(p::div10_wide(v,r)==v/10&&r==v%10);
        }
    }
    unsigned r=99;check(p::div10_wide(UINT64_MAX,r)==UINT64_MAX/10&&r==UINT64_MAX%10);
    uint64_t x=123456789;
    for(unsigned i=0;i<65536;++i){
        x=x*6364136223846793005ULL+1;
        unsigned rem=99;check(p::div10_wide(x,rem)==x/10&&rem==x%10);
        const int64_t v=int64_t(x&uint64_t(INT64_MAX));
        const auto s=p::format_hz(v);int64_t y=-1;
        check(std::string(s.data)==std::to_string(v));check(p::parse_hz(s.data,y)&&y==v);
    }
    // Actual native formatter: full physical domain, boundaries around
    // the high-word transition, independent std::to_string oracle.
    for(int64_t center:{int64_t(0),int64_t(UINT32_MAX),int64_t(UINT32_MAX)+1,int64_t(7000000000LL)}){
        for(int d=-32;d<=32;++d){
            const int64_t v=center+d;
            const auto got=p::format_rf_hz(v);
            check(v<0||v>7000000000LL?got.data[0]==0:std::string(got.data)==std::to_string(v));
        }
    }
    for(unsigned i=0;i<262144;++i){
        x=x*6364136223846793005ULL+1;
        const int64_t v=int64_t(x%7000000001ULL);
        const auto f=p::format_rf_hz(v);
        const auto expected=std::to_string(v);
        check(std::string(f.data)==expected);
        for(size_t j=expected.size();j<sizeof f.data;++j)check(f.data[j]==0);
        const uint32_t u=uint32_t(x);
        char guarded[12];for(auto& c:guarded)c='!';
        char* end=p::append_u32(guarded+1,u);
        check(std::string(guarded+1,end)==std::to_string(u)&&guarded[0]=='!'&&*end=='!');
        char range[24];for(auto& c:range)c='!';
        char* pos=range+1;
        *pos++='~';
        pos=p::append_rf_hz(pos,v);*pos++='-';
        const int64_t other=int64_t((x>>1)%7000000001ULL);
        pos=p::append_rf_hz(pos,other);
        check(std::string(range+1,pos)=="~"+expected+"-"+std::to_string(other)&&range[0]=='!'&&*pos=='!');
    }
    check(p::format_rf_hz(INT64_MAX).data[0]==0);
    for(int64_t v:{INT64_MIN,int64_t(-1),int64_t(7000000001LL),INT64_MAX}){
        char guard[12];for(auto& c:guard)c='!';
        check(p::append_rf_hz(guard+1,v)==guard+1);
        for(char c:guard)check(c=='!');
    }
    int64_t n=42;
    for(auto s:{"","-1","+1","1.5","1 MHz"," 1","1 ","9223372036854775808","999999999999999999999999999999"})
        check(!p::parse_hz(s,n)&&n==42);
    check(p::parse_hz("000123",n)&&n==123);
    check(p::format_hz(-1).data[0]==0);
    std::cout<<"NEPTUN_A08_PROFILE_TEXT_HOST_PASS checks="<<checks<<"\n";
}
