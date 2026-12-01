#include "profile_reader.hpp"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <string>
using namespace neptun_profile;
bool parse(const std::string& s,Profile& p){return Reader(s.data(),s.size()).parse(p);}
int main(){
    Profile p{};
    const std::string good=R"({"name":"LAB","bands":[{"name":"Range A","start_hz":1,"stop_hz":2},{"stop_hz":18446744073709551615,"name":"\u0410","start_hz":18446744073709551614}]})";
    assert(parse(good,p)&&p.count==2&&p.bands[0].start==1&&p.bands[1].stop==UINT64_MAX);
    assert(std::strcmp(p.bands[1].name,"\xd0\x90")==0);
    char out[5];display_name(p.bands[1].name,out,sizeof out);assert(std::strcmp(out,"?")==0);
    const char* bad[]={
        "", "{}", R"({"name":"x","bands":[]})", R"({"name":"x","bands":[{"name":"a","start_hz":0,"stop_hz":0}]})",
        R"({"name":"x","bands":[{"name":"a","start_hz":2,"stop_hz":1}]})",
        R"({"name":"x","bands":[{"name":"a","start_hz":1.0,"stop_hz":2}]})",
        R"({"name":"x","bands":[{"name":"a","start_hz":01,"stop_hz":2}]})",
        R"({"name":"x","bands":[{"name":"a","start_hz":1,"stop_hz":18446744073709551616}]})",
        R"({"name":"x","bands":[{"name":"a","start_hz":true,"stop_hz":2}]})",
        R"({"name":"x","bands":[{"name":"a","start_hz":1,"start_hz":1,"stop_hz":2}]})",
        R"({"name":"x","bands":[{"name":"a","start_hz":1,"stop_hz":2,}]})",
        R"({"name":"\uD800","bands":[{"name":"a","start_hz":1,"stop_hz":2}]})",
        R"({"name":"\u0000","bands":[{"name":"a","start_hz":1,"stop_hz":2}]})",
        R"({"name":" ","bands":[{"name":"a","start_hz":1,"stop_hz":2}]})",
        R"({"name":"x","bands":[{"name":"a","start_hz":1,"stop_hz":2}]} trailing)"
    };
    for(auto x:bad){assert(!parse(x,p));}
    for(size_t i=0;i<good.size();++i){assert(!parse(good.substr(0,i),p));}
    assert(parse(good,p));
    std::string many="{\"name\":\"x\",\"bands\":[";
    for(unsigned i=0;i<max_bands;++i){if(i)many+=",";many+="{\"name\":\"a\",\"start_hz\":1,\"stop_hz\":2}";}
    assert(parse(many+"]}",p)&&p.count==max_bands);
    assert(!parse(many+",{\"name\":\"a\",\"start_hz\":1,\"stop_hz\":2}]}",p));
    std::printf("P08A PROFILE HOST PASS; %zu truncated prefixes rejected\n",good.size());
}
