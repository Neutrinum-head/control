#include <cassert>
#include <cstdint>
#include <cstdio>
#include "hlog_analysis.hpp"
#if defined(HP03_M0_NAMESPACE_TEST)
namespace an=ui::external_app::neptun_ui_lab::neptun::analysis;
#else
namespace an=neptun::analysis;
#endif
static void check(int32_t a,int32_t b){const int64_t ref=int64_t(a)-b;assert(an::saturated_delta(a,b)==(ref>INT32_MAX?INT32_MAX:ref<INT32_MIN?INT32_MIN:int32_t(ref)));}
int main(){const int32_t values[]={INT32_MIN,INT32_MIN+1,-100000,-1,0,1,100000,INT32_MAX-1,INT32_MAX};for(auto a:values)for(auto b:values)check(a,b);uint32_t x=0x12564839;for(unsigned i=0;i<1000000;++i){x=x*1664525u+1013904223u;const auto a=int32_t(x);x=x*1664525u+1013904223u;check(a,int32_t(x));}std::puts("RR DELTA PASS 1000081 reference comparisons");}
