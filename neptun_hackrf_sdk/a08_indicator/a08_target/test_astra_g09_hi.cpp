// SPDX-License-Identifier: GPL-2.0-or-later
// UI scale endpoints, unchanged existing storage and setup wire. No RF hardware.
#include "scale_calibration.hpp"
#include "profile_storage.hpp"
#if !defined(NEPTUN_RF_CAL_ROLE)
#include "native_fp32.hpp"
#endif
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <vector>
namespace ni=neptun_indicator;
namespace cal=ni::scale_calibration;
namespace pe=ni::profiles;
namespace ps=ni::profile_storage;
using ni::Scale;
static bool same(const Scale& a,const Scale& b){
 return a.low==b.low&&a.step==b.step&&a.hysteresis==b.hysteresis&&a.segments==b.segments;
}
struct Wire{
 std::vector<uint8_t> data;size_t pos{};
 static bool write(void* p,const uint8_t* a,size_t n){auto& w=*static_cast<Wire*>(p);w.data.insert(w.data.end(),a,a+n);return true;}
 static bool read(void* p,uint8_t* a,size_t n){auto& w=*static_cast<Wire*>(p);if(n>w.data.size()-w.pos)return false;std::memcpy(a,w.data.data()+w.pos,n);w.pos+=n;return true;}
};
static pe::Profile profile(pe::Entry (&e)[1]){
 pe::Profile p{};p.entries=e;p.capacity=p.count=1;p.generation=5;p.revision=9;assert(p.name.assign("CAL"));
 assert(e[0].name.assign("CH 1"));e[0].settings.profile_generation=p.generation;e[0].settings.id=1;
 e[0].settings.range={100000000,100100000};e[0].settings.max_age_us=10000;e[0].enabled=true;
 assert(pe::valid(p,ps::lo,ps::hi));return p;
}
static Wire roundtrip(const pe::Profile& p){
 Wire w;uint32_t a=0,b=0;
 assert(ps::encode(p,&w,Wire::write,a));assert(w.data.size()==ps::header_bytes+ps::entry_bytes);
 pe::Entry e[1];auto q=profile(e);
 assert(ps::decode(q,w.data.size(),&w,Wire::read,b)&&a==b);
 assert(same(q.entries[0].settings.avg_scale,p.entries[0].settings.avg_scale));
 assert(same(q.entries[0].settings.act_scale,p.entries[0].settings.act_scale));
 Wire z;assert(ps::encode(q,&z,Wire::write,b)&&a==b&&z.data==w.data);
 return w;
}
static void old_wire(bool emit){
 unsigned n=0;
 for(int lo=-120;lo<=2;lo+=2)for(int hi=lo+1;hi<=3;hi+=3){
  pe::Entry e[1];auto p=profile(e);
  auto& s=e[0].settings;assert(cal::bounds(s.avg_scale,lo,hi));assert(cal::bounds(s.act_scale,lo-0.25>=-120?lo-0.25:lo,hi));
  auto w=roundtrip(p);if(emit)assert(std::fwrite(w.data.data(),1,w.data.size(),stdout)==w.data.size());
  ++n;
 }
 if(!emit)std::printf("G09_OLD_WIRE_FIXTURES %u profiles\n",n);
}
#if !defined(G09_LEGACY_WIRE) && !defined(NEPTUN_RF_CAL_ROLE)
struct LocalButton{int16_t value{};bool fail{};void set_text(const char*){fail=true;}};
struct Ui{
 pe::Entry e{};
 static void decimal(LocalButton& b,int16_t q){b.value=q;}
 bool field(unsigned n,LocalButton* b,int delta){auto& s=e.settings;
#include "g09_scale.inc"
  return false;
 }
};
static void new_ui(){
 unsigned checks=0;
 for(int l=-120;l<=2;++l){
  for(int h=4;h<=30;++h){
   Ui u;assert(cal::bounds(u.e.settings.avg_scale,l,3));assert(cal::bounds(u.e.settings.act_scale,l,0>l?0:3));
   for(unsigned f:{13u,15u}){
    auto& s=f==13?u.e.settings.avg_scale:u.e.settings.act_scale;
    const auto other=f==13?u.e.settings.act_scale:u.e.settings.avg_scale;
    const int initial=int(std::round(cal::high(s)));LocalButton b;
    assert(u.field(f,nullptr,h-initial)&&u.field(f,&b,0)&&!b.fail&&b.value==h*10);
    assert(std::abs(cal::high(s)-h)<1e-12&&same(other,f==13?u.e.settings.act_scale:u.e.settings.avg_scale));
    assert(u.field(f,nullptr,INT32_MAX)&&u.field(f,&b,0)&&b.value==300);
    assert(cal::high(s)<=30);
    assert(u.field(f-1,nullptr,INT32_MAX)&&u.field(f-1,&b,0)&&b.value==20);
    assert(cal::high(s)<=30&&s.low==2);
    assert(u.field(f-1,nullptr,INT32_MIN)&&u.field(f-1,&b,0)&&b.value==-1200);
    assert(cal::high(s)<=30&&s.low==-120);
    ++checks;
   }
  }
 }
 std::printf("G09_ACTUAL_CONFIG_MENU_HI_LO_PASS %u field pairs\n",checks);
}
static void validate(){
 uint64_t checks=0;const double inf=std::numeric_limits<double>::infinity(),nan=std::numeric_limits<double>::quiet_NaN();
 auto check=[&](double l,double h,unsigned n){
  Scale s{-70,1,0.5,n};auto old=s;
  const bool ok=n==60&&std::isfinite(l)&&std::isfinite(h)&&l>=-120&&l<=2&&h<=30&&h-l>=1;
  assert(cal::bounds(s,l,h)==ok);
  if(ok){assert(s.low==l&&s.step==(h-l)/60.0&&s.hysteresis==0.5&&s.segments==60&&cal::high(s)<=30);}
  else assert(same(s,old));
  ++checks;
 };
 for(int l=-122;l<=4;++l)for(int h=-122;h<=32;++h)for(double off:{-0.5,0.,0.5})check(l+off,h,60);
 for(double l:{-120.,-119.,-0.,0.,1.,2.,3.,inf,-inf,nan})for(double h:{-120.,-119.,3.,30.,31.,inf,-inf,nan})for(unsigned n:{0,59,60,61})check(l,h,n);
 for(double x:{-120.,-119.,2.,3.,30.})for(int side:{-1,1}){
  const double near=std::nextafter(x,side<0?-inf:inf);
  check(-120,near,60);check(near,30,60);
 }
 std::mt19937_64 rng(0x909);
 for(unsigned i=0;i<100000;++i){double l,h;uint64_t a=rng(),b=rng();std::memcpy(&l,&a,8);std::memcpy(&h,&b,8);check(l,h,60);}
 // The strict admission excludes >30, while high() corrects arithmetic
 // reconstruction residue from a legally selected 30 for all old LO positions.
 for(int l=-120;l<=2;++l){
  Scale s{-70,1,.5,60};assert(cal::bounds(s,l,30)&&std::abs(cal::high(s)-30)<1e-12&&cal::high(s)<=30);
  const auto save=s;assert(!cal::bounds(s,l,std::nextafter(30.,inf))&&same(s,save));
  assert(cal::edit_endpoint(s,false,l<2?1:-1)&&cal::high(s)<=30);
  assert(cal::zero_two(s,-550));assert(std::abs(cal::high(s)-30)<1e-11);
  assert(std::abs((-55.-s.low)/s.step-2)<1e-8);
  auto z=s;assert(!cal::zero_two(s,ni::presentation::unavailable)&&same(s,z));
  assert(!cal::zero_two(s,300)&&same(s,z));
 }
 std::printf("G09_BOUNDS_ZERO_PASS %llu independent endpoint cases + 123 legal max-HI and ZERO cases\n",(unsigned long long)checks);
}
static void new_wire(){
 unsigned checks=0;
 for(int h=4;h<=30;++h)for(int l=-120;l<=2;l+=3){
  pe::Entry e[1];auto p=profile(e);auto& s=e[0].settings;
  assert(cal::bounds(s.avg_scale,l,h)&&cal::bounds(s.act_scale,l,h));
  // Native setup already accepts complete finite scale fields without
  // changing receiver configuration, data format, or M4 code.
  ni::native_fp32::Config32 native{};
  assert(ni::settings_validation::native_compact(s,ps::lo,ps::hi)&&native.prepare(s));
  roundtrip(p);++checks;
 }
 std::printf("G09_NEW_HI_PROFILE_AND_UNCHANGED_NATIVE_SETUP_PASS %u profiles\n",checks);
}
#endif
int main(int argc,char**){
 if(argc>1){old_wire(true);return 0;}
 old_wire(false);
#if defined(NEPTUN_RF_CAL_ROLE)
 Scale s{-70,1,.5,60};assert(cal::bounds(s,-70,3));const auto old=s;
 assert(!cal::bounds(s,-70,30)&&same(s,old));assert(cal::edit_endpoint(s,true,100)&&std::abs(cal::high(s)-3)<1e-12);
 std::puts("G09_RF_CAL_OLD_HI_LIMIT_PASS");
#elif !defined(G09_LEGACY_WIRE)
 new_ui();validate();new_wire();
#endif
}
