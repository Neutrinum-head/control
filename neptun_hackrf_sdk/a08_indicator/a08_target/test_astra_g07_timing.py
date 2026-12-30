#!/usr/bin/env python3
"""Exercise literal G07 menu/tune/kick code between mocked HAL / RF / IPC boundaries."""
from pathlib import Path
import subprocess,sys,tempfile
t=Path(sys.argv[1]).resolve()
src=(t/'native_root.cpp').read_text()
menu=(t/'rf_menu.hpp').read_text()
def between(s,a,b): return s[s.index(a):s.index(b,s.index(a))]
def line(s,x):
 q=[v.strip() for v in s.splitlines() if x in v]
 assert len(q)==1,(x,q)
 return q[0]
D=Path(tempfile.mkdtemp())
def write(n,s): (D/n).write_text(s+'\n')
gate=between(src,'    systime_t mark_tune()', '    rc::ReuseGroup')
assert 'uint32_t tune_cycles_' in src and 'if(fine&&!fine_settled(tick,e.settle_ms!=0)){fail_live();return;}' in src
def dispatch_part(text):
 kick=text[text.index('void kick(){'):]
 return between(kick,'        const auto tick=chTimeNow();','        auto& rx=portapack::receiver_model;')+'#endif\n'
root=t.parents[2]
ref=subprocess.check_output(['git','show','be2f4dba3af33d014545994402e3dc024a486717:'+(t/'native_root.cpp').relative_to(root).as_posix()],cwd=root).decode()
issue=dispatch_part(src)
old_issue=dispatch_part(ref)
assert old_issue.index('!fine_settled(')<old_issue.index('scan_center_=')
assert issue.index('scan_center_=')<issue.index('!fine_settled(')<issue.index('if(!session_.running)return;')
kick=between(src,'    void kick(){','    __attribute__((noipa)) bool finish_capture(')
assert kick.index('!fine_settled(')<kick.index('cached_visit(')<kick.index('dispatch_controlled(')
write('prior.inc',old_issue)
prime=line(src,'if(changed){session_.capture.settle_tick=mark_tune();')
early=line(src,'scan_tick_=mark_tune()')
promote=line(src,'session_.capture.settle_tick=scan_tick_')
credit=between(src[src.index('// Waiting after DMA cannot'):],'fine?e.settle_ms:uint32_t(tick-cap.settle_tick)+delay',');')
assert 'if(share&&!delay&&cached_visit' in src
assert 'if(e.settle_ms<=1&&reuse_.settled_ticks==2)return false;' in src
cache_guard=between(src[src.index('bool cached_visit('):],'        if(e.settle_ms<=1','        auto& rx=portapack::receiver_model;')
write('cache.inc',cache_guard)
ui=between(menu[menu.index('bool field_io(unsigned'):],'            if(n==2)text=','        }else if(n>=42')
assert 'else if(n==5&&!v)text="0.5"' in ui
write('gate.inc',gate);write('prime.inc',prime);write('early.inc',early);write('promote.inc',promote);write('issue.inc',issue);write('ui.inc',ui);write('credit.inc',credit)
write('test.cpp',r"""
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include "rx_cycle.hpp"
#include "half_gate.hpp"
namespace rc=neptun_indicator::rx_cycle;
namespace bp=neptun_indicator::band_plan;
using std::size_t;
using systime_t=uint32_t;
#define CH_FREQUENCY 1000u
#define MS2ST(x) (((uint32_t(x)*1000u-1u)/1000u)+1u)
struct RIT {uint32_t COMPVAL;}; RIT rit; RIT *LPC_RITIMER=&rit;
static uint64_t real;static uint32_t clockHz,osBase,fineBase,readStep,fineReads;
static bool frozen,preempt;static uint64_t afterMark;
static uint32_t chTimeNow(){return osBase+uint32_t(real/(clockHz/1000));}
static uint32_t halGetCounterValue(){
 ++fineReads;
 if(preempt&&fineReads==3){real+=clockHz/400;preempt=false;}
 const uint32_t out=fineBase+uint32_t(frozen?0:real);
 real+=readStep;return out;
}
struct UI {
 struct Btn{char x[32]{};};void number(Btn& b,unsigned v){std::snprintf(b.x,sizeof b.x,"%u",v);}
 void render(unsigned n,unsigned v,Btn*b){
   const char*text=nullptr;
   if(true){
#include "ui.inc"
   }
   std::strcpy(b->x,text);
 }
};
bool eligible(uint16_t ms,uint32_t credit,bool fresh) {
 struct {uint16_t settle_ms; struct {unsigned max_age_us;} settings;} e{ms,{500}};
 struct {uint32_t settled_ticks; bool valid; bool fresh(unsigned,uint64_t,unsigned) const{return valid;}} reuse_{credit,fresh};
 const uint64_t now=0;const unsigned j=1;
#include "cache.inc"
 return true;
}
struct Unit {
 uint32_t tune_cycles_{},scan_tick_{},lastDelay=UINT32_MAX,lastCredit=0;
 bool scan_prepared_{},fault=false,issued=false;
 struct {
   struct {uint32_t settle_tick{};size_t index{};bool whole_band{},shared_center{};uint8_t blocks{};} capture;
   bool running=true;
 } session_;
 bool preview_{},multi{},stopDuringPlan{};
 struct {bool audio{};} s;
 struct State {struct {bool automatic{};} range;} state;
 const State& rx_state(size_t)const{return state;}
 uint64_t scan_center_{};
 unsigned planCycles{};
 size_t rx_count()const{return 6;}
 size_t enabled_from(size_t j){
   real+=planCycles;
   if(stopDuringPlan)session_.running=false;
   return multi?j:session_.capture.index;
 }
 uint64_t scan_next_center(){return 5000000000ULL;}
 struct {void clear(){}} reuse_;
 struct Entry{uint16_t settle_ms;bp::Config rf{};};
#include "gate.inc"
 void fail_live(){fault=true;}
 void prime(bool changed){
#include "prime.inc"
 }
 void early(){
#include "early.inc"
 }
 void finish(){
#include "promote.inc"
 }
 void kick(Entry e,bool prior=false){
   // Charge the same conservative test cost at the mask read, after the
   // captured tick. This also injects STOP at the old planning boundary.
   struct Mask {
     Unit& u;
     operator unsigned()const{
       if(u.preview_)return 0;
       real+=u.planCycles;
       if(u.stopDuringPlan)u.session_.running=false;
       return u.multi?3u:1u<<u.session_.capture.index;
     }
   } live_mask_{*this};
   if(prior){
#include "prior.inc"
     lastDelay=delay;lastCredit=
#include "credit.inc"
     ;
   }else{
#include "issue.inc"
     lastDelay=delay;lastCredit=
#include "credit.inc"
     ;
   }
   issued=true;
 }
};
static void reset(unsigned f,unsigned phase,uint32_t ib,uint32_t fb){
 clockHz=f;rit.COMPVAL=clockHz/1000-1;real=phase;osBase=ib;fineBase=fb;
 readStep=0;fineReads=0;frozen=false;preempt=false;
}
static void record(Unit& u,bool early){
 afterMark=real;if(early){u.early();u.finish();}else u.prime(true);
}
int main(){
 unsigned cache_cases=0;
 for(unsigned ms=0;ms<=200;++ms)for(unsigned c=0;c<=202;++c)for(bool f:{false,true}){
   assert(eligible(ms,c,f)==(f&&c>=ms&&!(ms<=1&&c==2)));++cache_cases;
 }
 std::printf("PASS actual cached donor eligibility across %u combinations\n",cache_cases);
 // Application menu presentation (same production edits/serialized slot as G05).
 UI ui;
 for(unsigned n=0;n<=200;++n){UI::Btn b;ui.render(5,n,&b);char exp[16];
   if(n==0)std::strcpy(exp,"0.5");else std::snprintf(exp,sizeof exp,"%u",n);
   assert(!std::strcmp(b.x,exp));}
 uint64_t fractional=0,integer=0;
 for(auto hz:{12000000u,96000000u,100000000u,200000000u})
 for(bool early:{false,true})for(unsigned ph:{0u,1u,37u,499u,500u,999u})
 for(auto ib:{0u,0xfffffffeu})for(auto fb:{0u,0xfffffff0u})
 for(unsigned us:{0u,1u,250u,499u,500u,501u,999u,1000u,1999u,2000u,21000u}){
   // Real clock in cycles; checks are independent of simulated RIT tick phase.
   reset(hz,ph*(hz/1000000),ib,fb);
   for(unsigned setting:{0u,1u}){ reset(hz,ph*(hz/1000000),ib,fb);
   Unit u;record(u,early);real+=uint64_t(us)*(hz/1000000);const auto before=real;
   readStep=1+hz/4000000u;u.kick({uint16_t(setting)});
   assert(!u.fault&&u.issued&&u.lastDelay==0&&u.lastCredit==setting);
   assert(real-afterMark>=hz/(setting?1000u:2000u)); // never admit DMA too early
   assert(real<=before+(hz/(setting?1000u:2000u))+readStep*2);++fractional; }
   for(auto n:{2u,5u,19u,20u,100u,200u}){
     reset(hz,ph*(hz/1000000),ib,fb);
     Unit w;record(w,early);real+=uint64_t(us)*(hz/1000000);
     const uint32_t elapsed=uint32_t(chTimeNow()-w.session_.capture.settle_tick),reads=fineReads;
     const uint64_t at=real;w.kick({uint16_t(n)});
     assert(!w.fault&&w.issued&&w.lastDelay==(n>elapsed?n-elapsed:0)&&at==real&&fineReads==reads);
     ++integer;
   }
 }
 // Model only the cost of the channel walk. Identical clocks for both builds.
 unsigned pairs=0,saved=0;
 for(unsigned ms:{0u,1u,2u,5u,200u})for(unsigned flags=0;flags<128;++flags)
 for(unsigned age:{0u,499u,500u,999u,1000u,1999u,2000u})
 for(bool early:{false,true}){
   Unit u[2];uint64_t end[2];
   for(unsigned k=0;k<2;++k){
     reset(12000000,11999,0xffffffffu,0xfffffff0u);
     auto& a=u[k];a.planCycles=120;
     a.session_.capture.whole_band=flags&1;a.multi=flags&2;
     a.s.audio=flags&4;a.preview_=flags&8;
     a.state.range.automatic=flags&16;a.session_.capture.shared_center=flags&32;
     record(a,early);real+=age*12;readStep=1;
     a.kick({uint16_t(ms),{0,0,uint8_t(flags&64?3:0)}},k==0);
     assert(a.issued&&!a.fault);
     if(ms<=1)assert(real-afterMark>=uint64_t(ms?12000:6000));
     end[k]=real;
   }
   assert(u[0].lastDelay==u[1].lastDelay&&u[0].lastCredit==u[1].lastCredit);
   assert(u[0].session_.capture.blocks==u[1].session_.capture.blocks);
   assert(u[0].scan_center_==u[1].scan_center_&&end[1]<=end[0]);
   if(ms>=2||(flags&12))assert(end[1]==end[0]);
   if(ms<=1&&!age&&!(flags&12))assert(end[0]-end[1]==120);
   saved+=end[1]<end[0];++pairs;
 }
 assert(saved>0);
 std::printf("D12_SETTLE_MODEL_PASS pairs=%u earlier=%u\n",pairs,saved);
 for(unsigned ms:{0u,1u,2u}){
   reset(12000000,0,0,0);Unit stopped;record(stopped,false);
   stopped.stopDuringPlan=true;readStep=1;stopped.kick({uint16_t(ms)});
   assert(!stopped.issued&&!stopped.fault);
 }
 // Accepted earlier tuner state remains aged; no artificial wait per visit.
 reset(200000000,0,0,0);Unit reused;record(reused,false);
 real+=300000;reused.prime(false);const auto old=real;readStep=1;reused.kick({1});
 assert(reused.issued&&real-old<=1);
 // Timer stops with coarse clock still running: no fake success, no infinite wait.
 reset(200000000,0,0,0);frozen=true;Unit broken;record(broken,false);readStep=5000;
 broken.kick({0});assert(broken.fault&&!broken.issued);
 // Invalid reload fails closed before IPC; preemption only lengthens actual dwell.
 reset(200000000,0,0,0);Unit bad;record(bad,false);rit.COMPVAL=0;bad.kick({0});
 assert(bad.fault&&!bad.issued);
 reset(200000000,0,0,0);Unit p;record(p,false);readStep=1;preempt=true;p.kick({0});
 assert(p.issued&&!p.fault&&real-afterMark>=clockHz/2000);
 std::printf("PASS actual extracted SET/PROFILE field renders=201; fine 0.5/1 ms cases=%llu; legacy integer paths=%llu; wrap, early SCAN, unchanged tune, stopped counter, preemption, bad period\n",(unsigned long long)fractional,(unsigned long long)integer);
}
""".replace('void render(unsigned n,unsigned v,Btn*b)','bool render(unsigned n,unsigned v,Btn*b)').replace('std::strcpy(b->x,text);','std::strcpy(b->x,text);return true;'))
for flag in (['-O2'],['-O1','-fsanitize=undefined','-fno-sanitize-recover=all']):
 subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',*flag,'-I'+str(t),str(D/'test.cpp'),'-o',str(D/'test')],check=True)
 subprocess.run([str(D/'test')],check=True)
