// SPDX-License-Identifier: GPL-2.0-or-later
// Isolated UI projection from already accepted laboratory display records.
#include "relative_zero.hpp"
#include "visual_peak.hpp"
#include <cassert>
#include <cstdio>
#include <algorithm>
#include <cmath>
namespace ni=neptun_indicator;
namespace rz=ni::relative_zero;
namespace cal=ni::scale_calibration;
namespace pv=ni::presentation;
static pv::Row row(int a,int b,unsigned x=0,unsigned y=0){
 return {x,y,int16_t(a),int16_t(b),int16_t(a),7};
}
int main(){
 unsigned long long cases=0,scales=0;unsigned worst=0;
 for(int hi=-100;hi<=30;hi+=2)for(int oldlo=-120;oldlo<=2;oldlo+=3){
  ni::Scale orig{-60,1,.5,60};if(!cal::bounds(orig,oldlo,hi))continue;
  for(int floor=-1200;floor<=hi*10;floor+=13){
   ni::Scale tmp=orig;rz::Projection p{};
   const bool ok=cal::zero_two(tmp,int16_t(floor));
   assert(p.prepare(orig,int16_t(floor))==ok);
   if(!ok)continue;
   assert(p.count(int16_t(floor))==0);
   assert(std::abs(cal::high(tmp)-cal::high(orig))<1e-10);
   for(int v=-1250;v<=350;v+=17){
    const auto expected=unsigned(std::clamp((0.1*v-0.1*floor)/(tmp.step*(29.0/30.0)),0.,60.)+0.5);
    const unsigned got=p.count(int16_t(v)),err=got>expected?got-expected:expected-got;
    assert(got<=60&&err<=1);worst=std::max(worst,err);++cases;
   }
   assert(p.count(pv::finite_min)==0&&p.count(pv::finite_max)==60);
   ++scales;
  }
 }
 ni::channel::Settings s{};
 assert(cal::bounds(s.avg_scale,-60,0));assert(cal::bounds(s.act_scale,-60,30));
 rz::State z;
 auto r=row(-800,-850);
 assert(z.start(s,r)&&z.active()&&r.primary_count==0&&r.secondary_count==0);
 assert(r.primary==-800&&r.secondary==-850);
 r=row(-700,-750);assert(z.update(r)&&r.primary_count>0&&r.secondary_count>0);
 ni::visual_peak::Pair peak;peak.avg.observe(r.primary_count,100);peak.act.observe(r.secondary_count,100);peak.flash.observe(r.secondary_count,100);
 const auto before=peak.packed(100);assert(before);
 r=row(-800,-850);assert(z.update(r)&&r.primary_count==0&&r.secondary_count==0);
 assert(peak.packed(200)==before);assert(peak.packed(5000)==0);
 z.restore(r);assert(!z.active()&&!r.primary_count&&!r.secondary_count&&r.primary==-800);
 auto invalid=row(-800,-850);invalid.flags=5;assert(!z.start(s,invalid)&&!z.active());
 invalid=row(-800,-850);invalid.secondary=pv::unavailable;assert(!z.start(s,invalid)&&!z.active());
 invalid=row(-1400,-1400);assert(!z.start(s,invalid)&&!z.active());
 invalid=row(-800,-850,61,0);assert(!z.start(s,invalid)&&!z.active());
 r=row(-400,-300,20,30);assert(z.start(s,r)&&r.primary_count==0&&r.secondary_count==0);
 z.restore(r);assert(r.primary_count==20&&r.secondary_count==30&&r.primary==-400&&r.secondary==-300);
 // The shared count routine and single validation of each start level
 // must not change the accepted domain or partially publish a projection.
 unsigned checked=0;
 for(int n=INT16_MIN;n<=INT16_MAX;++n)for(unsigned side=0;side<2;++side){
  auto x=side?row(-800,n,3,5):row(n,-850,3,5);
  const auto before=x;rz::State probe;
  rz::Projection a{},b{};
  const bool expected=pv::finite(x.primary)&&pv::finite(x.secondary)&&
      a.prepare(s.avg_scale,x.primary)&&b.prepare(s.act_scale,x.secondary);
  assert(probe.start(s,x)==expected&&probe.active()==expected);
  if(expected){assert(x.primary_count==0&&x.secondary_count==0);probe.restore(x);}
  assert(!probe.active()&&x.primary==before.primary&&x.secondary==before.secondary&&
      x.primary_count==before.primary_count&&x.secondary_count==before.secondary_count&&x.flags==before.flags);
  ++checked;
 }
 for(auto bad:{pv::unavailable,pv::zero_power,pv::below_range,pv::above_range})for(unsigned side=0;side<2;++side){
  // Rejection after the first valid prepare remains inactive, and the
  // next valid click must reinitialize both projections.
  rz::State probe;auto x=side?row(-800,bad,3,5):row(bad,-850,3,5);
  assert(!probe.start(s,x)&&!probe.active());
  x=row(-800,-850,7,9);assert(probe.start(s,x)&&probe.active());
  auto y=side?row(-800,bad,3,5):row(bad,-850,3,5);
  assert(!probe.update(y)&&y.primary_count==3&&y.secondary_count==5);
  probe.suspend();assert(probe.active()&&!probe.available());
  probe.restore(y);assert(!probe.active()&&y.primary_count==3&&y.secondary_count==5);
 }
 std::printf("G10B_START_REJECT_AND_NEXT_VALID_PASS %u level positions\n",checked);
 std::printf("G10_TEMP_ZERO_PROJECTION_PASS %llu scales %llu projected cases max LED error %u; zero and nonzero absolute baseline, reference zero\n",scales,cases,worst);
}
