// Independent endpoint, transactional validation and inclusive matching.
#include "hlog_search_core.hpp"
#include <cassert>
#include <cstdio>
#ifdef HP03_M0_NAMESPACE_TEST
namespace sr=ui::external_app::neptun_ui_lab::neptun::search;
#else
namespace sr=neptun::search;
#endif
using namespace sr;
int main(){
    Query q;using E=EditError;
    assert(edit_bound(q,1,"952.002",false)==E::none);
    assert(q.freq.enabled&&q.freq.lo==952002&&q.freq.hi==7100000);
    assert(edit_bound(q,2,"952.002",true)==E::none&&q.freq.lo==q.freq.hi);
    assert(edit_bound(q,2,"951",true)==E::order&&q.freq.hi==952002);
    assert(edit_bound(q,1,"",true)==E::none&&q.freq.lo==0&&q.freq.enabled);
    assert(edit_bound(q,2,"",false)==E::none&&!q.freq.enabled);
    assert(edit_bound(q,2,"7100.001",false)==E::range&&!q.freq.enabled);
    assert(edit_bound(q,2,"-1",false)==E::range);
    assert(edit_bound(q,3,"-60.1",false)==E::none&&q.level.lo==-601&&q.level.hi==INT32_MAX);
    assert(edit_bound(q,4,"-20",true)==E::none&&q.level.hi==-200);
    assert(edit_bound(q,5,"0",false)==E::range);
    assert(edit_bound(q,6,"200",false)==E::none&&q.width.lo==1&&q.width.hi==200);
    assert(edit_bound(q,7,"10.5",false)==E::none&&q.delta.lo==105);
    assert(edit_bound(q,9,"0.001",false)==E::none&&q.elapsed.lo==1);
    assert(edit_bound(q,10,"4294967.295",true)==E::none&&q.elapsed.hi==UINT32_MAX);
    assert(edit_bound(q,10,"4294967.296",true)==E::range);
    assert(edit_bound(q,11,"20261216",false)==E::none&&q.rtc.lo==civil_key(20261216000000ULL));
    assert(edit_bound(q,12,"20261216",true)==E::none&&q.rtc.hi==civil_key(20261216235959ULL));
    assert(edit_bound(q,12,"20260230",true)==E::format&&q.rtc.hi==civil_key(20261216235959ULL));
    assert(edit_bound(q,12,"20261215235959",true)==E::order);
    Sample s{952002,10,100,-400,-700,civil_key(20261216120000ULL)};assert(matches(q,s));
    s.rtc=0;assert(!matches(q,s));s.rtc=civil_key(20261216120000ULL);s.bw=0;assert(!matches(q,s));
    assert(edit_bound(q,0,"1",false)==E::format&&edit_bound(q,13,"1",false)==E::format);
    assert(edit_bound(q,1,"1,2",false)==E::format);
    assert(edit_bound(q,3,"214748364.8",true)==E::range);
    std::puts("F4.2 independent bounds PASS");
}
