#include "hlog_time_key.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#ifdef HP03_M0_NAMESPACE_TEST
namespace ck=ui::external_app::neptun_ui_lab::neptun::civil_clock;
#else
namespace ck=neptun::civil_clock;
#endif
static unsigned ref_days(unsigned y,unsigned m){if(m==2)return 28+(y%4==0);return m==4||m==6||m==9||m==11?30:31;}
int main(){
    uint32_t day=0;unsigned checks=0;
    for(unsigned y=2020;y<=2099;++y)for(unsigned m=1;m<=12;++m)for(unsigned d=1;d<=31;++d){
        const uint32_t date=y*10000+m*100+d;const bool valid=d<=ref_days(y,m);
        assert(ck::valid(date,0)==valid);if(!valid){assert(!ck::encode(date,0));continue;}
        for(unsigned sec: {0u,1u,59u,60u,3599u,3600u,43200u,86399u}){
            const uint32_t time=sec/3600*10000+sec/60%60*100+sec%60;
            const auto key=ck::encode(date,time);assert(key==day*86400u+sec+1u);
            auto s=ck::decode(key);assert(s.date==date&&s.time==time&&ck::tod(key)==sec);
            assert(ck::add(key,ck::limit-key)==ck::limit);assert(!ck::add(key,ck::limit-key+1u));++checks;
        }
        ++day;
    }
    assert(day==29220&&day*86400u==ck::limit);
    assert(!ck::encode(20191231,235959)&&!ck::encode(21000101,0)&&!ck::encode(20200230,0)&&!ck::encode(20200101,240000)&&!ck::encode(20200101,126000)&&!ck::encode(20200101,125960));
    assert(!ck::add(0,0)&&!ck::add(0,1)&&!ck::decode(0).date&&!ck::decode(ck::limit+1).date);
    std::printf("SRR civil time PASS: %u reference comparisons\n",checks);
}
