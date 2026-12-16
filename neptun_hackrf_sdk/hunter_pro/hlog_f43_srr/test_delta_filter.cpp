#include "hlog_search_core.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#ifdef HP03_M0_NAMESPACE_TEST
namespace sr=ui::external_app::neptun_ui_lab::neptun::search;
#else
namespace sr=neptun::search;
#endif
int main(){sr::Query q;uint32_t n=0;int32_t v[]={INT32_MIN,INT32_MIN+1,-1000,-1,0,1,1000,INT32_MAX-1,INT32_MAX};
for(int32_t a:v)for(int32_t b:v)for(int32_t l:v)for(int32_t h:v)if(l<=h)for(unsigned inv:{0u,8u}){
q.delta={l,h,true};q.inverted=inv;int64_t d=int64_t(a)-b;assert(sr::delta_accepts(q,a,b)==((d>=l&&d<=h)!=bool(inv)));++n;}
std::printf("SRR exact Delta / NOT PASS: %u cases\n",n);}
