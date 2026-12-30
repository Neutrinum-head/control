#!/usr/bin/env python3
"""G10: actual native select, capture display branch, renderer and lifetimes."""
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
assert 'if(changed){clear_channel(j,true);reset_pending_|=uint8_t(1u<<j);}' in extract(c,'bool finish_capture(')
assert '~ControllerView() {stop_live();stop_watchdog();}' in c
assert ':nav_((init_view(Actions{this,request}),nav))' in c
assert c.index('    Row rows_[geom::visible_rows];') < c.index('    NavigationView& nav_;')
assert 'class ControllerView final:public View {' in c
assert 'class ConfigMenu final:public View {' in (t/'rf_menu.hpp').read_text()
with tempfile.TemporaryDirectory() as d:
 p=Path(d)
 for name,s,sigs in [
  ('meter',v,['void Meter::present(']),
  ('button',b,['bool LocalButton::invoke()','bool LocalButton::on_key(','bool LocalButton::on_keyboard(','bool LocalButton::on_encoder(','bool LocalButton::on_touch(']),
  ('native',v,['void ControllerView::init_view(','void NativeView::bind(','void NativeView::focus_view(','void NativeView::selected(','void NativeView::dispatch(','void NativeView::bank_rotated(']),
  ('inline',c,['void update_meter(unsigned slot,']),
  ('placement',b,['void place(View& owner,','void place_button(View& self,']),
  ('controller',c,['void observe_visual(','void sample()','void clear_reading(','void clear_channel(','void reset_channels(','void refresh_rows(','void dispatch_request(Command c,unsigned slot)','void save_edit()','void refresh_and_resume()','static void request(void* p,Command c,unsigned slot)']),
  ('expired',(t/'channel_readout.hpp').read_text(),['inline bool expired('])]:
  parts='\n'.join(extract(s,x) for x in sigs).replace('NativeView::','ControllerView::').replace('NativeView*','ControllerView*')
  parts=parts.replace('actions_=actions;\n#endif','actions_=actions;')
  (p/(name+'.inc')).write_text(parts)
 a=v.index('#if !defined(NEPTUN_RF_CAL_ROLE)\n__attribute__((section(".rodata.ui.external_app.neptun_indicator.meter_colors")')
 z=v.index('void Meter::paint',a)
 (p/'paint.inc').write_text(v[a:v.index('}\n#endif\n#if defined(NEPTUN_RF_CAL_ROLE) || defined(NEPTUN_INDICATOR_VIEW_METHODS)',a)])
 a=c.index('#if !defined(NEPTUN_RF_CAL_ROLE)\n        // state.record is a display-only copy')
 z=c.index('#if defined(NEPTUN_RF_CAL_ROLE)\n        const bool whole_band',a)
 (p/'capture_ui.inc').write_text(c[a:z])

 src=r'''
#include "meter_render.hpp"
#include "relative_zero.hpp"
#include <string>
#include <string_view>
#include "auto_range.hpp"
#include "visual_peak.hpp"
#include "../a08_5/layout.hpp"
#include "widget_layout.hpp"
#include <vector>
#include <cassert>
#include <algorithm>
#include <cstdio>
namespace met=neptun_indicator::meter_render;
namespace rz=neptun_indicator::relative_zero;
namespace pv=neptun_indicator::presentation;
namespace geom=neptun_indicator::layout;
namespace model::c {enum class Quality{Fresh,Invalid};}
namespace cr {namespace sc=model;struct Record {pv::Row row{};model::c::Quality q{model::c::Quality::Invalid};uint64_t end_us{};model::c::Quality quality()const{return q;}};
#include "expired.inc"
}
static const cr::Record& empty_record(){static const cr::Record r{};return r;}
using MeterPeaks=uint32_t;
using Coord=int;using Dim=int;
struct Point{int a,b;int x()const{return a;}int y()const{return b;}};
struct Rect{int x,y,w,h;int left()const{return x;}int top()const{return y;}int width()const{return w;}int height()const{return h;}};
struct Color{
 uint32_t v;static constexpr Color RGB(uint32_t n){return {n};}
 static constexpr Color black(){return RGB(0);}static constexpr Color green(){return RGB(0xff00);}
 static constexpr Color yellow(){return RGB(0xffff00);}static constexpr Color red(){return RGB(0xff0000);}
 static constexpr Color grey(){return RGB(0x808080);}static constexpr Color dark_grey(){return RGB(0x404040);}
};
namespace font{constexpr int fixed_5x8=1;}
struct Style{int font;Color bg,fg;};
struct Painter{
 uint32_t pixels[2][60]{};std::string words[2];unsigned draws{};
 void fill_rectangle(Rect r,Color c){
  if(r.w==240&&r.h==30){for(auto& line:pixels)for(auto& n:line)n=c.v;return;}
  assert(r.w==2&&r.h==10&&r.x>=4&&(r.x-4)%3==0);
  unsigned j=(r.y-3)/13,k=(r.x-4)/3;assert(j<2&&k<60);pixels[j][k]=c.v;++draws;
 }
 void draw_string(Point p,Style,std::string_view text){assert(p.x()==186&&text.size()==7);unsigned j=(p.y()-4)/13;assert(j<2);words[j]=text;}
};
struct Parent{bool dirty()const{return false;}};
struct Widget {
 Rect placed{};const Style* styled{};void* parent_{};
 void set_parent_rect(Rect r){placed=r;}
 void set_style(const Style* s){styled=s;}
};
struct View:Widget {
 std::vector<Widget*> children;
 void add_child(Widget* w){assert(w&&!w->parent_);w->parent_=this;children.push_back(w);}
};
static Rect rect(geom::Region r){return {Coord(r.x),Coord(r.y),Dim(r.w),Dim(r.h)};}
struct Meter:Widget{
 met::Frame desired_{},painted_{};bool paint_valid_{};unsigned dirties{};
 void set_dirty(){++dirties;}Rect screen_rect()const{return {0,0,240,30};}Parent* parent()const{return nullptr;}
 void present(const cr::Record&,uint16_t=0,MeterPeaks=0,uint8_t=0);void paint(Painter&);
};
#include "meter.inc"
#include "paint.inc"
static void screen(Meter& m,Painter& p){
 m.paint(p);for(unsigned j=0;j<2;++j){
  for(unsigned k=0;k<60;++k)assert(p.pixels[j][k]==meter_colors[j][met::pixel(m.desired_,j,k)].v);
  char value[8];met::text<true,true>(m.desired_,j,value);assert(p.words[j]==value);
 }
}
enum class Command:uint8_t {Select,Enable,Audio,Run,Settings,Profiles,Page,BankNext,BankPrev,AutoGain,FixedGain,GuardUp,GuardDown};
enum class KeyEvent{Select,Other};using KeyboardEvent=int;using EncoderEvent=int32_t;

struct TouchEvent{enum class Type{Start,End,Move};Type type;Point point;};
struct LocalButton:Widget{
 enum Tint:uint8_t {Default,Cyan,Yellow,Green,Red,Gray};
 std::string caption;Tint ink{};
 void set_text(const char* s){caption=s;}
 void set_tinted_text(const char* s,Tint t){caption=s;ink=t;}
 void as_label(){enabled_=false;}
 void bind_action(void* owner,void(*select)(void*,LocalButton&),void(*rotate)(void*,LocalButton&,int32_t)){owner_=owner;select_=select;rotate_=rotate;}
 int id{};bool enabled_{true},tracking_{},armed_{};using Select=void(*)(void*,LocalButton&);using Rotate=void(*)(void*,LocalButton&,int32_t);
 void* owner_{};Select select_{};Rotate rotate_{};
 bool invoke();bool on_key(KeyEvent);bool on_keyboard(KeyboardEvent);bool on_encoder(EncoderEvent);bool on_touch(TouchEvent);
 void set_dirty(){} bool focused{};void focus(){focused=true;} Rect screen_rect()const{return {0,0,70,14};}
};
#include "button.inc"
struct Actions{void* context{};void(*request)(void*,Command,unsigned){};};
#include "placement.inc"
namespace neptun_indicator::native_storage{constexpr unsigned channel_slots=6;}
namespace pe{namespace c=neptun_indicator::channel;
struct Entry{bool enabled=true;neptun_indicator::channel::Settings settings{};};}
namespace mr{int bounded(int v,int d,int lo,int hi){return std::clamp(v+d,lo,hi);}}
static uint32_t tick=100;
static uint32_t chTimeNow(){return tick;}
struct ControllerView:View {
 struct Row{LocalButton name,audio,enable,frequency;Meter meter;bool initialized{};};
 Actions actions_{};Style small_{font::fixed_5x8,Color::black(),Color::grey()};
 LocalButton profile_;Row rows_[6];LocalButton footer_[3];bool running_{};uint8_t bank_{};
 LocalButton& run_button(){return footer_[0];}
 static void selected(void*,LocalButton&);static void bank_rotated(void*,LocalButton&,int32_t);void dispatch(LocalButton&);
 void init_view(Actions);void focus_view();void bind(LocalButton&,geom::Region,int16_t,LocalButton::Rotate=nullptr);
 void clear(unsigned i){rows_[i].initialized=false;rows_[i].meter.present(empty_record());}
#include "inline.inc"
 const int nav_;
 static constexpr unsigned capacity=8;struct{size_t page{},next{};bool running{},owned{};} session_;
 struct{unsigned count=6;uint64_t revision=1;} active_;
 struct{pe::Entry entry[8];pe::Entry* active(){return entry;}} banks_;
 struct Runtime{cr::Record record;uint16_t rails{};int16_t band{};struct{unsigned rate{};} diag;
 neptun_indicator::visual_peak::Pair peaks{};neptun_indicator::auto_range::State range{};struct{uint8_t level{};bool active{};} guard;
 bool timing_valid{};uint32_t physical_blocks{},shared_visits{};uint64_t cursor{};rz::State relative{};};
 using ChannelRuntime=Runtime;
 Runtime runtime_[capacity]{};
 struct{bool active()const{return false;}} zero_;
 struct Preview{Meter* meter;};Preview* preview_{};
 struct Counter{unsigned resets{};void clear(){++resets;}} reuse_,visit_round_;
 bool scan_prepared_{},dirty_{};uint64_t scan_center_{};uint8_t reset_pending_{};
 unsigned edits{},last_edit=99,writes{},drains{},queues{},invalidations{},banks{},failure{};uint64_t now=100;
 enum class Reset:uint8_t{Stop,Start,Profile};
 ControllerView():nav_((init_view({this,request}),1)){
  // Same child ordering as former NativeView ctor, before all controller members.
  assert(children.size()==34&&children[0]==&profile_&&profile_.id==22);
  for(unsigned i=0;i<6;++i){
   const auto& row=rows_[i];auto k=1+i*5;
   assert(children[k]==&row.name&&children[k+1]==&row.frequency&&children[k+2]==&row.audio&&children[k+3]==&row.enable&&children[k+4]==&row.meter);
   assert(row.name.id==int(i*3)&&row.audio.id==int(i*3+1)&&row.enable.id==int(i*3+2)&&!row.initialized);
   assert(row.name.owner_==this&&row.name.select_==selected&&!row.name.rotate_&&row.audio.rotate_==bank_rotated&&row.enable.rotate_==bank_rotated);
   assert(row.frequency.placed.w==110&&row.meter.placed.w==240&&row.meter.placed.h==30);
  }
  assert(children[31]==&footer_[0]&&children[32]==&footer_[1]&&children[33]==&footer_[2]);
  assert(footer_[0].caption=="START"&&footer_[1].caption=="PROFILE"&&footer_[2].caption=="SET");
  for(auto* w:children)assert(w->parent_==this);
  focus_view();assert(footer_[0].focused);
  for(auto& e:banks_.entry){e.settings.audio=true;e.settings.max_age_us=10000;e.settings.comparison.threshold_db=30;}
  refresh();
 }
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
 void feed(unsigned j,unsigned a,unsigned b,int da=-600,int db=-580,bool fresh=true,unsigned flags=7){
  auto& state=runtime_[j];state.record.q=fresh?model::c::Quality::Fresh:model::c::Quality::Invalid;state.record.row={a,b,int16_t(da),int16_t(db),int16_t(da),uint8_t(flags)};state.record.end_us=now;state.rails=fresh?0:3;
#include "capture_ui.inc"
 }
#include "controller.inc"
};
#include "native.inc"
int main(){
 for(unsigned ms:{1u,2u,5u,10u}){
  ControllerView o;tick=0xfffffff0u;o.start_live();
  for(unsigned j=0;j<6;j++){
   auto& s=o.runtime_[j];s.range.mode(true);
   o.feed(j,21+j,39+j);
   assert(s.range.observe(24,20,true,true,0,8192));o.clear_channel(j,true);
  }
  tick+=ms+40;o.sample();
  for(unsigned j=0;j<6;j++){
   auto& m=o.rows_[j].meter;Painter p;screen(m,p);
   auto& s=o.runtime_[j];
   assert(!m.desired_.available&&m.desired_.peaks==((21+j)|((39+j)<<8)));
   for(unsigned k=0;k<2;k++){
    o.feed(j,1,2);
    const bool changed=s.range.observe(24,20,true,true,0,32);
    assert(changed==(k==1));if(changed)o.clear_channel(j,true);
   }
   o.feed(j,1,2);o.sample();screen(m,p);
   assert(m.desired_.available&&m.desired_.count[1]==2&&m.desired_.peaks==((21+j)|((39+j)<<8)));
   o.feed(j,0,0,0,0,false);
   assert(s.range.observe(24,20,false,false,3,0));o.clear_channel(j,true);
   o.sample();screen(m,p);assert(m.desired_.rails==3&&!m.desired_.available);
   o.feed(j,1,2);o.sample();screen(m,p);assert(m.desired_.guard==60&&!m.desired_.rails);
  }
  tick+=4000;o.sample();
  for(unsigned j=0;j<6;j++){
   auto& m=o.rows_[j].meter;
   assert(!m.desired_.guard&&!m.desired_.peaks);
   o.feed(j,20,34);o.clear_channel(j,true);
  }
  o.request_stop();
  for(auto& r:o.rows_)assert(!r.meter.desired_.peaks);
 }
 std::puts("D23_SIX_AR_CAPTURE_UI_PASS peak,clip,recovery,expiry,stop,tick_wrap");
 for(unsigned j=0;j<6;++j){
  ControllerView o;auto& row=o.rows_[j];auto& btn=row.name;auto& m=row.meter;auto& state=o.runtime_[j];Painter p;tick=100;
  assert(!btn.on_key(KeyEvent::Other));btn.on_key(KeyEvent::Select);assert(o.edits==1&&o.last_edit==j);
  o.dispatch_request(Command::Run,0);for(unsigned i=0;i<6;++i)o.feed(i,20,30,-400,-300);o.sample();screen(m,p);
  assert(m.desired_.count[0]==20&&m.desired_.count[1]==30);
  const auto rev=o.active_.revision;const auto wr=o.writes,ds=o.drains,qs=o.queues;
  btn.on_key(KeyEvent::Select);assert(state.relative.active()&&m.desired_.guard==255&&!m.desired_.count[0]&&!m.desired_.count[1]);
  assert(state.record.row.primary==-400&&state.record.row.secondary==-300&&m.desired_.db[0]==-400&&m.desired_.db[1]==-300&&!m.desired_.peaks);
  screen(m,p);assert(p.words[0]=="R   -40"&&p.words[1]=="R   -30");
  for(unsigned i=0;i<6;++i)if(i!=j)assert(!o.runtime_[i].relative.active());
  assert(o.active_.revision==rev&&o.edits==1&&o.writes==wr&&o.drains==ds&&o.queues==qs);
  tick=120;o.feed(j,25,35,-350,-250);o.sample();screen(m,p);assert(m.desired_.count[0]>0&&m.desired_.count[1]>0&&m.desired_.peaks&&state.relative.active());
  const auto pk=m.desired_.peaks;tick=150;o.feed(j,20,30,-400,-300);o.sample();screen(m,p);assert(m.desired_.peaks==pk&&!m.desired_.count[0]);
  tick=5000;o.sample();screen(m,p);assert(m.desired_.peaks==0);
  btn.on_touch({TouchEvent::Type::Start,{1,1}});btn.on_touch({TouchEvent::Type::End,{1,1}});
  assert(!state.relative.active()&&m.desired_.guard==0&&state.record.row.primary_count==20&&state.record.row.secondary_count==30);
  screen(m,p);assert(p.words[0]=="    -40"&&m.desired_.peaks==uint16_t(20|(30<<8)));
  tick=6000;o.feed(j,0,2,-800,-850);o.sample();screen(m,p);
  btn.on_key(KeyEvent::Select);screen(m,p);assert(state.relative.active()&&!m.desired_.count[0]&&!m.desired_.count[1]);
  tick=6020;o.feed(j,0,0,-700,-750);o.sample();screen(m,p);assert(m.desired_.count[0]>0&&m.desired_.count[1]>0&&m.desired_.peaks);
  o.feed(j,0,0,-800,-850,false);o.sample();screen(m,p);assert(state.relative.active()&&!m.desired_.available&&m.desired_.guard==255);
  o.feed(j,0,0,-700,-750);o.sample();screen(m,p);assert(state.relative.active()&&m.desired_.available&&m.desired_.count[0]>0);
  o.feed(j,20,30,-700,-750,true,5);o.sample();screen(m,p);assert(state.relative.active()&&!m.desired_.available);
  o.feed(j,0,0,-800,-850);o.sample();screen(m,p);assert(state.relative.active()&&!m.desired_.count[0]);
  o.now=20000;o.sample();screen(m,p);assert(state.relative.active()&&!m.desired_.available&&m.desired_.guard==255);
  o.feed(j,0,0,-700,-750);o.sample();screen(m,p);assert(state.relative.active()&&m.desired_.available&&m.desired_.count[0]>0);
  row.enable.on_encoder(1);assert(o.runtime_[j].range.automatic&&!state.relative.active());
  o.feed(j,3,5,-600,-650);o.sample();screen(m,p);assert(m.desired_.available&&!m.desired_.guard);
  assert(m.desired_.count[0]==3&&m.desired_.count[1]==5);
  btn.on_key(KeyEvent::Select);assert(state.relative.active()&&state.relative.available()&&!m.desired_.count[0]);
  o.feed(j,41,48,-300,-220);o.sample();screen(m,p);
  const auto event=m.desired_.peaks;assert(event&&m.desired_.guard==255);
  assert(state.range.observe(24,20,true,true,0,8192));o.clear_channel(j,true);
  o.sample();screen(m,p);assert(!state.relative.active()&&!m.desired_.available&&m.desired_.peaks==event);
  o.feed(j,12,14,-500,-550);o.sample();screen(m,p);assert(m.desired_.available&&!m.desired_.guard);
  assert(m.desired_.count[0]==12&&m.desired_.count[1]==14&&m.desired_.peaks==event);
  btn.on_key(KeyEvent::Select);assert(state.relative.active());
  row.enable.on_key(KeyEvent::Select);assert(!o.banks_.entry[j].enabled&&!state.relative.active());
  btn.on_key(KeyEvent::Select);assert(!state.relative.active()&&o.edits==1&&!m.desired_.peaks);
  row.enable.on_key(KeyEvent::Select);o.feed(j,0,0,-800,-850);btn.on_key(KeyEvent::Select);
  o.dispatch_request(Command::Run,0);assert(!o.session_.running&&!state.relative.active());btn.on_key(KeyEvent::Select);assert(o.edits==2);
  o.dispatch_request(Command::BankNext,0);assert(!state.relative.active());
  o.banks_.entry[j].settings.mode=pe::c::Mode::Guard;o.dispatch_request(Command::Run,0);o.feed(j,21,31,-390,-290);o.sample();screen(m,p);
  const auto guard=m.desired_;btn.on_key(KeyEvent::Select);assert(!state.relative.active()&&met::equal(guard,m.desired_)&&guard.guard==30);
 }
 std::puts("G10_ACTUAL_SELECT_CAPTURE_PAINT_PEAK_LIFETIME_PASS all 6 channels");
}
'''
 (p/'test.cpp').write_text(src)
 for name,flags in [('HOST',['-O2']),('UBSan',['-O1','-fsanitize=undefined','-fno-sanitize-recover=all'])]:
  subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',*flags,'-I'+str(t),str(p/'test.cpp'),'-o',str(p/name)],check=True)
  print(name,flush=True);subprocess.run([str(p/name)],check=True)
