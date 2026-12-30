#!/usr/bin/env python3
"""Exercise exact native event and lifetime source through a mock UI owner."""
from pathlib import Path
import subprocess,tempfile
t=Path(__file__).resolve().parent
v=(t/'native_view.cpp').read_text(); h=(t/'native_view.hpp').read_text()
b=(t/'local_button.cpp').read_text(); c=(t/'native_root.cpp').read_text()
def extract(s,sig):
 a=s.index(sig); k=s.index('{',a)+1;depth=1
 while depth:
  depth+=(s[k]=='{')-(s[k]=='}');k+=1
 return s[a:k]
# Actual wiring and unchanged native owner lifecycle call sites.
assert all(x in v for x in ('bind(row.name,wl::channel_name(i),int16_t(i*3));','bind(row.audio,wl::channel_audio(i),int16_t(i*3+1),bank_rotated);','bind(row.enable,wl::channel_enable(i),int16_t(i*3+2),bank_rotated);'))
for sig,mode in [('void stop_live()', 'Stop'),('void start_live()', 'Start'),('bool change_bank(int delta)','Profile'),('static void finished(void* p,bool applied)','Profile')]:
 assert 'reset_channels(Reset::'+mode+');' in extract(c,sig)
assert 'if(changed){clear_channel(j);reset_pending_|=uint8_t(1u<<j);}' in extract(c,'bool finish_capture(')
assert '~ControllerView() {stop_live();stop_watchdog();}' in c
with tempfile.TemporaryDirectory() as d:
 p=Path(d)
 for name,s,sigs in [
  ('meter',v,['void Meter::present(','void Meter::reference(']),
  ('button',b,['bool LocalButton::invoke()','bool LocalButton::on_key(','bool LocalButton::on_keyboard(','bool LocalButton::on_encoder(','bool LocalButton::on_touch(']),
  ('native',v,['void NativeView::selected(','void NativeView::dispatch(','void NativeView::bank_rotated(']),
  ('inline',h,['void reference(unsigned slot,','void update_meter(unsigned slot,']),
  ('controller',c,['void sample()','void clear_reading(','void clear_channel(','void reset_channels(','void refresh_rows(','void dispatch_request(Command c,unsigned slot)','void save_edit()','void refresh_and_resume()','static void request(void* p,Command c,unsigned slot)']),
  ('expired',(t/'channel_readout.hpp').read_text(),['inline bool expired('])]:
  (p/(name+'.inc')).write_text('\n'.join(extract(s,x) for x in sigs))
 src=r'''
#include "meter_render.hpp"
#include "auto_range.hpp"
#include "visual_peak.hpp"
#include "../a08_5/layout.hpp"
#include <cassert>
#include <algorithm>
#include <cstdio>
namespace met=neptun_indicator::meter_render;
namespace pv=neptun_indicator::presentation;
namespace geom=neptun_indicator::layout;
namespace model::c {enum class Quality{Fresh,Invalid};}
namespace cr {namespace sc=model;struct Record {pv::Row row{};model::c::Quality q{model::c::Quality::Invalid};uint64_t end_us{};model::c::Quality quality()const{return q;}};
#include "expired.inc"
}
static const cr::Record& empty_record(){static const cr::Record r{};return r;}
using MeterPeaks=uint32_t;
struct Meter{
 met::Frame desired_{},painted_{}; bool paint_valid_=true; uint8_t reference_[2]{255,0};unsigned dirties{};
 void set_dirty(){++dirties;}
 void present(const cr::Record&,uint16_t=0,MeterPeaks=0,uint8_t=0);void reference(bool,bool);
};
#include "meter.inc"
enum class Command:uint8_t {Select,Enable,Audio,Run,Settings,Profiles,Page,BankNext,BankPrev,AutoGain,FixedGain,GuardUp,GuardDown};
enum class KeyEvent{Select,Other};using KeyboardEvent=int;using EncoderEvent=int32_t;
struct Point{int a,b;int x()const{return a;}int y()const{return b;}};
struct Rect{int left()const{return 0;}int top()const{return 0;}int width()const{return 70;}int height()const{return 14;}};
struct TouchEvent{enum class Type{Start,End,Move};Type type;Point point;};
struct LocalButton{
 int id{};bool enabled_{true},tracking_{},armed_{};using Select=void(*)(void*,LocalButton&);using Rotate=void(*)(void*,LocalButton&,int32_t);
 void* owner_{};Select select_{};Rotate rotate_{};
 bool invoke();bool on_key(KeyEvent);bool on_keyboard(KeyboardEvent);bool on_encoder(EncoderEvent);bool on_touch(TouchEvent);
 void set_dirty(){} void focus(){} Rect screen_rect()const{return {};}
};
#include "button.inc"
struct Actions{void* context{};void(*request)(void*,Command,unsigned){};};
struct NativeView{
 struct Row{LocalButton name,audio,enable;Meter meter;bool initialized=true;};
 Row rows_[6];Actions actions_;
 static void selected(void*,LocalButton&);static void bank_rotated(void*,LocalButton&,int32_t);void dispatch(LocalButton&);
 explicit NativeView(Actions a):actions_(a){for(unsigned i=0;i<6;++i){
  auto set=[&](LocalButton& b,unsigned k){b.id=int(i*3+k);b.owner_=this;b.select_=selected;if(k)b.rotate_=bank_rotated;};
  set(rows_[i].name,0);set(rows_[i].audio,1);set(rows_[i].enable,2);
 }}
 void clear(unsigned i){rows_[i].initialized=false;rows_[i].meter.present(empty_record());}
#include "inline.inc"
};
#include "native.inc"
namespace neptun_indicator::native_storage{constexpr unsigned channel_slots=6;}
namespace pe{namespace c{enum class Mode{Manual,Guard};}
struct Entry{bool enabled=true;struct {c::Mode mode=c::Mode::Manual;bool audio=true;uint64_t max_age_us=10000;struct{int threshold_db=30,hysteresis_db=0;} comparison;} settings;};}
namespace mr{int bounded(int v,int d,int lo,int hi){return std::clamp(v+d,lo,hi);}}
static uint32_t chTimeNow(){return 100;}
struct ControllerView:NativeView {
 static constexpr unsigned capacity=8;struct{size_t page{},next{};bool running{},owned{};} session_;
 struct{unsigned count=6;uint64_t revision=1;} active_;
 struct{pe::Entry entry[8];pe::Entry* active(){return entry;}} banks_;
 struct Runtime{cr::Record record;uint16_t rails{};int16_t band{};struct{unsigned rate{};} diag;
 neptun_indicator::visual_peak::Pair peaks{};neptun_indicator::auto_range::State range{};struct{uint8_t level{};bool active{};} guard;
 bool timing_valid{};uint32_t physical_blocks{},shared_visits{};uint64_t cursor{};};
 Runtime runtime_[capacity]{};
 struct{bool active()const{return false;}} zero_;
 struct Preview{Meter* meter;};Preview* preview_{};
 struct Counter{unsigned resets{};void clear(){++resets;}} reuse_,visit_round_;
 bool scan_prepared_{},dirty_{};uint64_t scan_center_{};uint8_t reset_pending_{};
 unsigned edits{},last_edit=99,writes{},drains{},queues{},invalidations{},banks{},failure{};uint64_t now=100;
 enum class Reset:uint8_t{Stop,Start,Profile};
 ControllerView():NativeView({this,request}){}
 Runtime& rx_state(unsigned i){return runtime_[i];}
 const pe::Entry& rx_entry(unsigned i)const{return banks_.entry[i];}
 unsigned rx_count()const{return active_.count;}
 bool clock_now(uint64_t& n){n=now;return true;}
 void fail_live(){++failure;session_.running=false;}
 void refresh_metadata(unsigned i,size_t j){rows_[i].initialized=true;runtime_[j].guard.level=banks_.entry[j].settings.mode==pe::c::Mode::Guard?30:0;}
 void refresh(){refresh_rows(true);}
 void request_stop(){session_.running=session_.owned=false;reset_channels(Reset::Stop);refresh();}
 void start_live(){session_.running=session_.owned=true;reset_channels(Reset::Start);refresh();}
 bool change_bank(int){++banks;reset_channels(Reset::Profile);refresh();return true;}
 unsigned enabled_from(unsigned j){return j;}
 void edit(size_t j,bool=false,bool=false){++edits;last_edit=j;}
 void status(const char*,bool,bool){}
 bool drain_capture(bool){++drains;return true;}
 void invalidate_rx(unsigned){++invalidations;}
 void queue_next(){++queues;}
 void save_profile(){++writes;dirty_=false;}
 void feed(unsigned j,unsigned a,unsigned b){
  auto& r=runtime_[j];r.record.q=model::c::Quality::Fresh;r.record.row={a,b,-600,-580,-600,7};r.record.end_us=now;r.rails=0;
  r.peaks.avg.observe(a,chTimeNow());r.peaks.act.observe(b,chTimeNow());r.peaks.flash.observe(b,chTimeNow());
 }
#include "controller.inc"
};
int main(){
 for(unsigned j=0;j<6;++j){
  ControllerView o;auto& row=o.rows_[j];auto& btn=row.name;auto& m=row.meter;
  assert(!btn.on_key(KeyEvent::Other));btn.on_key(KeyEvent::Select);assert(o.edits==1&&o.last_edit==j);
  o.dispatch_request(Command::Run,0);for(unsigned i=0;i<6;++i)o.feed(i,10+i,20+i);o.sample();const auto before=m.desired_;
  const auto rev=o.active_.revision;auto gain=o.runtime_[j].range;const auto wr=o.writes,ds=o.drains,qs=o.queues;
  btn.on_key(KeyEvent::Select);assert(m.reference_[0]!=255&&!m.desired_.count[0]&&!m.desired_.count[1]);
  assert(m.desired_.db[0]==before.db[0]&&m.desired_.db[1]==before.db[1]&&m.desired_.guard==255);
  for(unsigned i=0;i<6;++i)if(i!=j)assert(o.rows_[i].meter.reference_[0]==255);
  assert(o.active_.revision==rev&&o.edits==1&&o.writes==wr&&o.drains==ds&&o.queues==qs);
  assert(o.runtime_[j].range.step==gain.step&&o.runtime_[j].range.automatic==gain.automatic);
  btn.on_touch({TouchEvent::Type::Start,{1,1}});btn.on_touch({TouchEvent::Type::Move,{90,1}});btn.on_touch({TouchEvent::Type::End,{90,1}});
  assert(m.reference_[0]!=255);
  btn.on_touch({TouchEvent::Type::Start,{1,1}});btn.on_touch({TouchEvent::Type::End,{1,1}});assert(met::equal(m.desired_,before));
  o.now=20000;btn.on_key(KeyEvent::Select);assert(m.reference_[0]==255);
  o.feed(j,14,24);o.runtime_[j].rails=3;btn.on_key(KeyEvent::Select);assert(m.reference_[0]==255);
  o.feed(j,14,24);o.runtime_[j].record.row.flags=5;btn.on_key(KeyEvent::Select);assert(m.reference_[0]==255);
  o.feed(j,14,24);btn.on_key(KeyEvent::Select);assert(m.reference_[0]==14);
  o.now=40000;o.sample();assert(m.reference_[0]==14&&!m.desired_.available);
  btn.on_key(KeyEvent::Select);assert(m.reference_[0]==255);
  o.feed(j,14,24);btn.on_key(KeyEvent::Select);o.feed(j,19,30);o.sample();assert(m.reference_[0]==14);
  row.enable.on_key(KeyEvent::Select);assert(!o.banks_.entry[j].enabled&&m.reference_[0]==255);
  o.feed(j,14,24);btn.on_key(KeyEvent::Select);assert(m.reference_[0]==255&&o.edits==1);
  row.enable.on_key(KeyEvent::Select);assert(o.banks_.entry[j].enabled);
  o.feed(j,14,24);btn.on_key(KeyEvent::Select);
  bool snd=o.banks_.entry[j].settings.audio;row.audio.on_key(KeyEvent::Select);assert(o.banks_.entry[j].settings.audio!=snd&&m.reference_[0]!=255);
  row.enable.on_encoder(1);assert(o.runtime_[j].range.automatic&&m.reference_[0]==255);
  o.feed(j,14,24);btn.on_key(KeyEvent::Select);o.clear_channel(j);o.sample();assert(m.reference_[0]==255);
  o.feed(j,14,24);btn.on_key(KeyEvent::Select);o.dispatch_request(Command::Run,0);assert(!o.session_.running&&m.reference_[0]==255);
  btn.on_key(KeyEvent::Select);assert(o.edits==2);o.dispatch_request(Command::BankNext,0);assert(o.banks==1&&m.reference_[0]==255);
  o.banks_.entry[j].settings.mode=pe::c::Mode::Guard;o.dispatch_request(Command::Run,0);o.feed(j,21,31);o.sample();
  const auto guard=m.desired_;const auto grev=o.active_.revision;
  btn.on_key(KeyEvent::Select);assert(m.reference_[0]==255&&met::equal(guard,m.desired_)&&o.active_.revision==grev&&guard.guard==30);
  row.audio.on_encoder(1);assert(o.runtime_[j].guard.level==31);
  o.session_.running=false;btn.on_key(KeyEvent::Select);assert(o.edits==2);
 }
 std::puts("G08_ACTUAL_NATIVE_SELECT_TOUCH_AND_REL_LIFETIME_PASS 6 channels");
}
'''
 (p/'test.cpp').write_text(src)
 for name,flags in [('HOST',['-O2']),('UBSan',['-O1','-fsanitize=undefined','-fno-sanitize-recover=all'])]:
  subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',*flags,'-I'+str(t),str(p/'test.cpp'),'-o',str(p/name)],check=True)
  print(name,flush=True);subprocess.run([str(p/name)],check=True)
