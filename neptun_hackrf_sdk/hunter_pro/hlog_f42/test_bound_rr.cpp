// Differential test of 32-bit parser and shared calendar against CI47 reference.
#include "hlog_search_core.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#ifdef HP03_M0_NAMESPACE_TEST
namespace sr=ui::external_app::neptun_ui_lab::neptun::search;
#else
namespace sr=neptun::search;
#endif
using namespace sr;
int main(){
    using E=EditError;
    const char samples[][24]={"0","-0","+1","-1","4294967295","4294967296","2147483648","-2147483648","4294967.295","4294967.296","214748364.7","-214748364.8","0.001","001.20","1.","1.0001",".5","1,2","--1"," 1","1e3","18446744073709551616",""};
    uint32_t count=0;
    auto verify=[&](const char* s,unsigned d){
        const char* p=s;int64_t a=0,b=0;bool valid=fixed(p,d,a)&&!*p;
        auto e=bound_number(s,d,b);
        if(valid&&a>=-int64_t(UINT32_MAX)&&a<=int64_t(UINT32_MAX)){assert(e==E::none&&a==b);}
        else assert(e!=E::none);
        ++count;
    };
    for(const auto& s:samples)for(unsigned d=0;d<=3;++d)verify(s,d);
    uint32_t x=0x12345678u;
    for(unsigned i=0;i<100000;++i){x=x*1664525u+1013904223u;char s[32];std::snprintf(s,sizeof s,"%s%u.%03u",i&1?"-":"",unsigned(x/1000),unsigned(x%1000));verify(s,3);}
    Query q;
    for(unsigned y=2020;y<=2099;++y)for(unsigned m=1;m<=12;++m)for(unsigned d=1;d<=31;++d){
        uint32_t date=y*10000+m*100+d;char s[16];std::snprintf(s,sizeof s,"%08u",unsigned(date));
        const auto e=edit_bound(q,11,s,false);assert((e==E::none)==civil(uint64_t(date)*1000000u));++count;
    }
    std::printf("F4.2 RR parser / calendar differential PASS: %u comparisons\n",unsigned(count));
}
