#include "hlog_search_core.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#ifdef HP03_M0_NAMESPACE_TEST
namespace ns=ui::external_app::neptun_ui_lab::neptun::search;
#else
namespace ns=neptun::search;
#endif
using namespace ns;
int main(){
    Query q;assert(q.valid());assert(pair("950.125,960.000",3,0,7100000,q.freq));assert(q.freq.lo==950125&&q.freq.hi==960000);
    assert(pair("-50.0,-10.5",1,-2000,1000,q.level));assert(q.level.lo==-500&&q.level.hi==-105);
    assert(!pair("1.0001,2",3,0,7100000,q.freq));assert(!pair("99999999999999999999999,2",3,0,7100000,q.freq));assert(!pair("2,1",3,0,7100000,q.freq));assert(!pair("1,2junk",3,0,7100000,q.freq));assert(!pair("1.",3,0,7100000,q.freq));
    assert(pair("1,100",0,1,UINT32_MAX,q.width));assert(pair("20,80",1,0,UINT32_MAX,q.delta));assert(pair("0,4294967.295",3,0,UINT32_MAX,q.elapsed));
    assert(rtc_pair("20261201000000,20261231235959",q.rtc));assert(!rtc_pair("20260229000000,20261231235959",q.rtc));assert(!rtc_pair("20261201000000,20261231246000",q.rtc));assert(!rtc_pair("20261201000000,2026123123595",q.rtc));assert(civil(20240229000000ULL));
    Sample s{950125,1000,1,-500,-800,civil_key(20261201000000ULL)};assert(matches(q,s));s.bw=0;assert(!matches(q,s));s.bw=1;s.rtc=0;assert(!matches(q,s));s.rtc=civil_key(20261231235959ULL);assert(matches(q,s));s.khz=960001;assert(!matches(q,s));
    assert(name_matches("HUNTER_ABC.nhj","abc"));assert(!name_matches("HUNTER_ABC.nhj","abcd"));assert(name_matches("", ""));assert(name_valid("TEST_01"));assert(!name_valid("../foo"));
    q.scope=Scope::period;assert(q.valid());assert(rtc_pair("",q.rtc));assert(!q.valid());
    Pages p;Hit hit{};std::strcpy(hit.name,"HUNTER_a.nhj");unsigned checks=0;
    for(uint64_t first=0;first<120;first+=9){p.reset(first,first/9);uint64_t expected=0,files=0;for(unsigned f=0;f<31;++f){p.begin_file();for(unsigned n=0;n<f%8;++n){hit.ordinal=n+1;hit.physical=f*100+n;assert(p.add(hit));++checks;}if(f%5==0){p.discard();continue;}assert(p.commit(hit.name,true));expected+=f%8;++files;}
        assert(p.records()==expected&&p.files()==files);assert(p.record_used()==(first>=expected?0:(expected-first>9?9:expected-first)));assert(p.file_used()<=9);
        unsigned k=0;uint64_t rank=0;for(unsigned f=0;f<31;++f)if(f%5!=0)for(unsigned n=0;n<f%8;++n,++rank)if(rank>=first&&rank-first<9){assert(p.record(k).physical==f*100+n);++k;++checks;}assert(k==p.record_used());
    }
    p.reset();assert(p.add(hit));assert(p.records()==0&&p.record_used()==0);p.discard();assert(p.record_used()==0);assert(p.commit(hit.name,true));assert(p.files()==1&&p.records()==0&&p.file(0).first.ordinal==0);
    // Exercise the actual direct-store path and stale-tail removal after reusing a page.
    p.reset();uint8_t raw[48];for(unsigned i=0;i<48;++i)raw[i]=uint8_t(i+1);
    assert(p.add("HUNTER_abcdefghijklmnopqrstuvwxyz.nhj",raw,77,5,civil_key(20261201000000ULL)));
    assert(p.commit("HUNTER_abcdefghijklmnopqrstuvwxyz.nhj",false));
    assert(p.record(0).physical==77&&p.record(0).ordinal==5&&p.record(0).rtc==civil_key(20261201000000ULL));
    assert(!std::memcmp(p.record(0).frame,raw,48)&&!std::memcmp(p.file(0).first.frame,raw,48));
    p.reset();assert(p.add("A.nhj",raw,99,7,456));assert(p.add("B.nhj",raw,100,8,457));assert(p.commit("A.nhj",false));
    assert(p.record(0).physical==99&&p.record(1).physical==100&&p.file(0).first.ordinal==7);
    for(unsigned i=6;i<48;++i)assert(p.record(0).name[i]==0);
    p.reset();char too_long[49];std::memset(too_long,'x',48);too_long[48]=0;assert(!p.add(too_long,raw,1,1,0));assert(p.records()==0&&p.record_used()==0);
    std::printf("F4 search core PASS: %u page checks; Pages=%zu Query=%zu\n",checks,sizeof(Pages),sizeof(Query));
}
