// SPDX-License-Identifier: GPL-2.0-or-later
// Isolated UI projection from already accepted laboratory display records.
#include "relative_zero.hpp"
#include "auto_range.hpp"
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
static void gain_and_scales(){
 unsigned pairs=0;
 for(unsigned l=0;l<=40;l+=8)for(unsigned v=0;v<=62;v+=2){
  for(unsigned k=0;k<256;++k){
   const unsigned a=std::min(k*8,l+v),used=std::min(a&~7u,l);
   const auto actual=ni::gain_step::applied(l,v,k);
   assert(actual.lna==l-used&&actual.vga==v-(a-used));
   ++pairs;
  }
  ni::auto_range::State ar;
  assert(!ar.observe(l,v,true,true,1,32768));
  ar.mode(true);
  const unsigned limit=(l+v+7)/8;
  for(unsigned step=0;step<limit;++step){
   assert(!ar.observe(l,v,true,true,0,8191));
   assert(ar.observe(l,v,true,true,0,8192)&&ar.step==step+1);
  }
  assert(!ar.observe(l,v,false,false,1,0)&&ar.step==limit);
  for(unsigned step=limit;step;--step){
   for(unsigned interrupt=0;interrupt<3;++interrupt){
    for(unsigned i=0;i<3;++i)assert(!ar.observe(l,v,true,true,0,128));
    assert(!ar.observe(l,v,interrupt!=0,interrupt!=1,0,interrupt==2?129:128));
    assert(ar.weak==0&&ar.step==step);
   }
   for(unsigned i=0;i<4;++i)assert(ar.observe(l,v,true,true,0,128)==(i==3));
   assert(ar.step==step-1);
  }
  assert(ar.observe(l,v,false,false,1,0)==bool(limit));
  ar.mode(true);
  for(unsigned n=0;n<limit+2;++n){
   const auto next=std::min(limit,n*2u+2);
   const auto old=ar.step;
   const bool change=ar.observe(l,v,false,false,2,0);
   assert(change==(old!=next)&&ar.step==next&&!ar.weak);
  }
  for(unsigned n=limit;n;n--){
   assert(!ar.observe(l,v,true,true,0,32)&&ar.weak==2);
   assert(!ar.observe(l,v,true,false,0,32)&&!ar.weak);
   assert(!ar.observe(l,v,true,true,0,33)&&ar.weak==1);
   assert(!ar.observe(l,v,true,true,0,32)&&ar.weak==3);
   assert(ar.observe(l,v,true,true,0,128)&&!ar.weak&&ar.step==n-1);
  }
  ar.mode(false);assert(!ar.step&&!ar.weak);
 }
 cal::ZeroRun<6> z;z.start();
 for(unsigned sweep=0;sweep<11;++sweep)for(unsigned j=0;j<6;++j)
 for(unsigned tile=0;tile<=j;++tile){
  auto r=row(-900+int(j)+int(tile)+int(sweep),-700+int(j)-int(tile)-int(sweep));
  const bool more=z.capture(j,r,tile==j,false);
  assert(more==!(sweep==10&&j==5&&tile==j));
 }
 assert(z.state==z.Ready&&!z.remaining);
 for(int j=0;j<6;++j){
  const auto& b=z.channels[j];
  assert(b.sweeps==11&&b.avg==-891+2*j&&b.act==-701+j);
  ni::channel::Settings s{};
  for(auto* scale:{&s.avg_scale,&s.act_scale}){
   assert(cal::bounds(*scale,-100,0));
   const auto code=scale==&s.avg_scale?b.avg:b.act;
   assert(cal::zero_two(*scale,code));
   assert(std::abs(cal::high(*scale))<1e-10);
   assert(std::abs((code*.1-scale->low)/scale->step-2)<1e-10);
  }
  const auto lo=s.avg_scale.low;
  rz::State rel;auto r=row(b.avg,b.act,2,2);
  assert(rel.start(s,r)&&!r.primary_count&&!r.secondary_count);
  r=row(b.avg+100,b.act+120,8,12);
  assert(rel.update(r)&&r.primary_count&&r.secondary_count);
  assert(r.primary==b.avg+100&&r.secondary==b.act+120&&s.avg_scale.low==lo);
  rel.restore(r);assert(r.primary_count==8&&r.secondary_count==12&&!rel.active());
  assert(rel.start(s,r));
  rel.suspend(); // ordinary missing measurement
  r=row(-600,-500,23,31);assert(rel.update(r)&&rel.available());
  rel.restore(r);assert(!rel.active()&&r.primary_count==23&&r.secondary_count==31);
 }
 for(int fault=0;fault<11;++fault){
  z.start();
  for(int i=0;i<11;i++)for(int j=0;j<6;j++)for(int tile=0;tile<3;tile++){
   const int delta=i==fault?300:0;
   auto v=row(-850+j+tile+delta,-670-j-tile+delta);
   z.capture(j,v,tile==2,false);
  }
  for(int j=0;j<6;j++)assert(z.channels[j].avg==-848+j&&z.channels[j].act==-670-j);
 }
 std::printf("D23_GAIN_ZERO_REL_PASS pairs=%u channels=6 sweeps=11 contaminated=11\n",pairs);
}
int main(){
 gain_and_scales();
 ni::Scale boundary{};
 for(int lo=-120;lo<=2;lo++){
  assert(cal::bounds(boundary,lo,8));
  assert(cal::zero_two(boundary,22)&&std::abs(boundary.low-2.)<1e-12);
  assert(!cal::zero_two(boundary,23));
 }
 assert(cal::bounds(boundary,-120,0)&&cal::zero_two(boundary,-1160));
 assert(std::abs(boundary.low+120.)<1e-12&&!cal::zero_two(boundary,-1161));
 assert(cal::bounds(boundary,-120,30));
 unsigned exact=0;
 for(int span=1;span<=1500;++span){
  rz::Projection p;assert(p.prepare(boundary,int16_t(300-span)));
  for(int x=0;x<=span;++x){
   const int n=(120*x+span)/(2*span);
   assert(p.count(int16_t(300-span+x))==n);
   ++exact;
  }
 }
 std::printf("D25_REL_Q23_EXACT_PASS %u\n",exact);
 unsigned long long cases=0,scales=0;unsigned worst=0;
 for(int hi=-100;hi<=30;hi+=2)for(int oldlo=-120;oldlo<=2;oldlo+=3){
  ni::Scale orig{-60,1,.5,60};if(!cal::bounds(orig,oldlo,hi))continue;
  for(int floor=-1200;floor<=hi*10;floor+=13){
   ni::Scale tmp=orig;rz::Projection p{};
   const bool ok=cal::zero_two(tmp,int16_t(floor));
   assert(p.prepare(orig,int16_t(floor))==(floor<hi*10));
   if(ok)assert(floor<hi*10); // no formerly legal projection lost
   if(!ok)continue;
   assert(p.count(int16_t(floor))==0);
   assert(std::abs(cal::high(tmp)-cal::high(orig))<1e-10);
   for(int v=-1250;v<=350;v+=17){
    const int span=hi*10-floor;
    const auto expected=unsigned(std::clamp((120*(v-floor)+span)/(2*span),0,60));
    const unsigned got=p.count(int16_t(v)),err=got>expected?got-expected:expected-got;
    assert(got<=60&&!err);worst=std::max(worst,err);++cases;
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
