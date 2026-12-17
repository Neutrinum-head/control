#include "hlog_analysis.hpp"
#include <cassert>
#include <iostream>
#ifdef HP03_M0_NAMESPACE_TEST
namespace an=ui::external_app::neptun_ui_lab::neptun::analysis;
#else
namespace an=neptun::analysis;
#endif
int main(){an::Cache c;c.reset();c.seed(950000);c.add(950000,1,100,-300,-700);c.add(950000,1,100,-200,-800);c.add(950000,2,300,-400,-500);c.add(950001,3,500,-100,-500);auto* s=c.find(950000);assert(s&&s->count==2&&s->first==100&&s->last==300&&s->peak==-200&&s->delta==600&&c.rank(*s)==1);assert(c.rank(*c.find(950001))==2);c.ignore(950002,2);assert(c.ignored(950000)==1&&c.ignored(949999)==0);for(unsigned i=0;i<100;++i)c.add(10000+i,10+i,100,-300,-700);assert(c.rank(*s)==0&&s->count==2);c.reset();c.add(950000,3,100,-200,-700);c.add(950000,2,90,-200,-700);assert(!c.counts_valid()&&c.rank(*c.find(950000))==0);c.reset();for(unsigned i=0;i<64;++i)c.ignore(10000+i,0);c.ignore(90000,0);assert(c.ignored(10000)==1&&c.ignored(90000)==2);std::cout<<"F4.1 ANALYSIS PASS exact keys, unique frames, ties, rank overflow, ignore, time, peak, delta; cache="<<sizeof(c)<<" B\n";}
