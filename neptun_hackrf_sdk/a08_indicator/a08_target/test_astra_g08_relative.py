#!/usr/bin/env python3
"""Extract exact draft presentation paths and exercise on host only."""
import pathlib,subprocess,tempfile,sys
repo=pathlib.Path(__file__).resolve().parents[3]
t=repo/'neptun_hackrf_sdk/a08_indicator/a08_target'
s=(t/'native_view.cpp').read_text()
def function(sig):
 a=s.index(sig);start=s.index('{',a);depth=1;i=start+1
 while depth:
  depth+=(s[i]=='{')-(s[i]=='}');i+=1
 return s[a:i]
with tempfile.TemporaryDirectory() as d:
 p=pathlib.Path(d)
 (p/'actual.inc').write_text(function('void Meter::present(')+'\n'+function('void Meter::reference('))
 src=r'''
#include "meter_render.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
namespace met=neptun_indicator::meter_render;
namespace pv=neptun_indicator::presentation;
namespace geom { constexpr unsigned segments=60; }
namespace model::c { enum class Quality{Fresh,Invalid}; }
namespace cr {struct Record{pv::Row row{};model::c::Quality q{model::c::Quality::Fresh};model::c::Quality quality()const{return q;}};}
using MeterPeaks=uint32_t;
struct Meter {
 met::Frame desired_{},painted_{};bool paint_valid_=true;uint8_t reference_[2]{255,0};unsigned dirties{};
 void set_dirty(){++dirties;}
 void present(const cr::Record&,uint16_t=0,MeterPeaks=0,uint8_t=0);
 void reference(bool,bool=false);
};
#include "actual.inc"
static cr::Record row(unsigned a,unsigned b,int16_t db=-600){
 cr::Record r;r.row.primary_count=a;r.row.secondary_count=b;r.row.primary=db;r.row.secondary=db+20;r.row.flags=7;return r;
}
int main(){
 unsigned checks=0;
 for(unsigned a=0;a<=60;++a)for(unsigned b=0;b<=60;++b){
  Meter m,n;auto r=row(a,b);m.present(r);n.present(r);auto original=m.desired_;
  m.reference(true);
  m.present(r);
  assert(!m.paint_valid_&&m.reference_[0]==a&&m.reference_[1]==b&&m.desired_.guard==255);
  assert(m.desired_.count[0]==0&&m.desired_.count[1]==0&&m.desired_.peaks==0);
  assert(m.desired_.db[0]==original.db[0]&&m.desired_.db[1]==original.db[1]);
  assert(met::equal(n.desired_,original)&&n.reference_[0]==255);
  char text[8];met::text<true,true>(m.desired_,0,text);assert(std::strcmp(text,"R   -60")==0);
  for(unsigned x=0;x<=60;++x){
   auto q=row(x,60-x,-317);const uint32_t peaks=0x01000000u|(uint32_t(60-x)<<16)|0x0f14u;
   m.present(q,0,peaks);
   assert(m.desired_.count[0]==(x>a?x-a:0)&&m.desired_.count[1]==(60-x>b?60-x-b:0));
   assert(m.desired_.guard==255&&m.desired_.peaks==0&&m.desired_.db[0]==-317&&m.desired_.db[1]==-297);
   ++checks;
  }
  m.reference(false);m.present(r);assert(met::equal(m.desired_,original));
  m.reference(true);m.present(r);m.reference(false,true);m.present(r);assert(met::equal(m.desired_,original));
  m.reference(false,true);assert(m.reference_[0]==255);
  // Active relation continues to be visibly marked when readings unavailable.
  m.reference(true);r.q=model::c::Quality::Invalid;m.present(r);
  assert(m.desired_.guard==255&&!m.desired_.available&&!m.desired_.count[0]);m.reference(false);m.present(r);
  assert(m.desired_.guard==0&&!m.desired_.available);m.reference(true);assert(m.reference_[0]==255);
  r.q=model::c::Quality::Fresh;m.present(r,4);m.reference(true);assert(m.reference_[0]==255);
  for(int16_t v:{pv::unavailable,pv::zero_power,pv::below_range,pv::above_range}){
   r.row.primary=v;m.present(r);m.reference(true);assert(m.reference_[0]==255);
  }
  r.row.primary=-600;m.present(r);m.reference(false);assert(m.reference_[0]==255);
 }
 std::printf("G08_REL_HOST_PASS %u relative count pairs; absolute dB/independent channel/invalid/overload/cancel/restore\n",checks);
}
'''
 (p/'test.cpp').write_text(src)
 for name,flags in [('HOST',['-O2']),('UBSan',['-O1','-fsanitize=undefined','-fno-sanitize-recover=all'])]:
  subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',*flags,'-I'+str(t),str(p/'test.cpp'),'-o',str(p/name)],check=True)
  print(name,flush=True);subprocess.run([str(p/name)],check=True)
