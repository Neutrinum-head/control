#include "iq_gap.hpp"
#include <cassert>
using neptun_indicator::iq_gap::Run;
int main(){
    Run r;
    r.accept(0,10,20); r.accept(1,20,10); assert(!r.id);
    r.accept(1,0,1000); assert(r.id==1 && r.intervals==0 && r.max_age_us==1000);
    r.accept(1,0,7000); assert(r.intervals==0 && r.max_age_us==7000);
    r.accept(2,30000,34000); assert(r.intervals==1 && r.max_gap_us==30000 && r.above_30ms==0);
    r.accept(3,61000,70000); assert(r.intervals==2 && r.max_gap_us==31000 && r.above_30ms==1 && r.max_age_us==9000);
    r.accept(4,61000,62000); assert(r.intervals==3 && r.id==4);
    r.accept(5,60000,62000); assert(r.intervals==3 && r.id==4 && r.source_us==61000);
    r.accept(6,UINT64_C(4294968000)+61000,UINT64_C(4294969000)+61000);
    assert(r.max_gap_us==UINT32_MAX && r.above_30ms==2);
    r.intervals=UINT32_MAX;
    r.accept(7,r.source_us+50000,r.source_us+51000); assert(r.intervals==UINT32_MAX && r.above_30ms==2);
    assert(Run::sum(UINT32_MAX,2)==UINT32_MAX && Run::sum(5,7)==12);
    r={}; assert(!r.id && !r.intervals && !r.max_gap_us);
}
