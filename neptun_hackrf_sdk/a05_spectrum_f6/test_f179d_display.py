"""Compile the entire actual SpectrumPlot (not a copied paint branch)
against a display framebuffer adapter. --old deliberately fails A11."""
from pathlib import Path
import subprocess,tempfile,sys,tarfile,io
lane=Path(__file__).resolve().parent
old=False
s=(subprocess.check_output(['git','show','31fc2bfbed2c824edf85bc4e12fa673cbb4dd90d:neptun_hackrf_sdk/a05_spectrum_f6/main.cpp'],cwd=lane,text=True) if old else (lane/'main.cpp').read_text())
def cut(a,b):return s[s.index(a):s.index(b,s.index(a))]
# C2 removes the redundant debug-widget UI, not operational counters or errors.
assert 'frame_line' not in s and 'F000000 D000000 G000000 P0000' not in s
assert 'T000 S000 C000 D000 I000 U000' not in s
frame=cut('void M4LabView::show_frame(uint32_t fft_ticks){','void M4LabView::shutdown_owned')
assert 'plot.waterfall_frame();' in frame and 'if(seq_!=UINT32_MAX)++seq_;' in frame
assert 'if(gaps_!=UINT32_MAX)++gaps_;' in s and '"RX FRAME INVALID"' in s
pre=r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <string>
#include <string_view>
#include <map>
#include <array>
#include <vector>
#include <algorithm>
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
namespace neptun_config_wire {constexpr unsigned offset=432;}
#include "csv_wire.hpp"
#include "native_ui.hpp"
#include "native_setup_cursor.hpp"
#include "manual_cal.hpp"
#include "waterfall_history.hpp"
#include "measurement.hpp"
#define F10E_UI_ATTR
struct Color{uint16_t x;static constexpr Color RGB(unsigned x){return {uint16_t(((x>>8)&0xf800)|((x>>5)&0x7e0)|((x>>3)&31))};}bool operator==(const Color& b)const{return x==b.x;}};
struct Point{int a,b;int x()const{return a;}int y()const{return b;}};
struct Rect{int x,y,w,h;int left()const{return x;}int top()const{return y;}int width()const{return w;}int height()const{return h;}int bottom()const{return y+h;}};
struct Font{int w{8},h{16};int char_width()const{return w;}};
namespace ui {namespace font {const Font fixed_5x8{5,8};}}
struct Style{Font font;Color background,foreground;};
using Canvas=std::array<Color,240*320>;
struct Display{
 Canvas pixels{};Rect target{};unsigned offset=0,starts=0,scrolls=0,sets=0,disables=0,writes=0;
 int top=0,bottom=320,pos=0;bool scrolling=false;
 void scroll_set_area(int a,int b){assert(a>=0&&b<=320&&b>a&&(b-a)%2==0);top=a;bottom=b;scrolling=true;++sets;}
 int scroll_set_position(int p){assert(scrolling);pos=p%(bottom-top);return top+pos;}
 int scroll(int n){assert(scrolling&&n==2);++scrolls;return scroll_set_position(pos+bottom-top-n);}
 void scroll_disable(){assert(scrolling);scrolling=false;++disables; /* driver retains internal pos until explicit reset */}
 Color visual(int x,int y)const{if(scrolling&&y>=top&&y<bottom)y=top+(pos+y-top)%(bottom-top);return pixels[y*240+x];}
 void start_pixels(Rect r){if(starts)assert(offset==unsigned(target.w*target.h));assert(r.x>=0&&r.y>=0&&r.w>0&&r.h>0&&r.x+r.w<=240&&r.y+r.h<=320);target=r;offset=0;++starts;}
 void stream_pixels(const Color* b,unsigned n){writes+=n;for(unsigned i=0;i<n;++i){assert(offset<unsigned(target.w*target.h));unsigned p=offset++;int x=target.x+int(p%unsigned(target.w)),y=target.y+int(p/unsigned(target.w));assert(x>=0&&x<240&&y>=0&&y<320);pixels[y*240+x]=b[i];}}
};
namespace portapack {Display display;}
namespace ui {
void scroll_set_area(int a,int b){portapack::display.scroll_set_area(a,b);}
void scroll_disable(){portapack::display.scroll_disable();}
int scroll_set_position(int p){return portapack::display.scroll_set_position(p);}
int scroll(int delta){return portapack::display.scroll(delta);}
}
struct Painter{
 bool quick=true;std::map<int,std::string> lines;std::map<int,Color> colors;
 void fill_rectangle(Rect r,Color c){for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x){assert(x>=0&&x<240&&y>=0&&y<320);portapack::display.pixels[y*240+x]=c;}}
 void draw_rectangle(Rect r,Color c){fill_rectangle({r.x,r.y,r.w,1},c);fill_rectangle({r.x,r.y+r.h-1,r.w,1},c);fill_rectangle({r.x,r.y,1,r.h},c);fill_rectangle({r.x+r.w-1,r.y,1,r.h},c);}
 void draw_string(Point p,const Style& st,std::string_view t){lines[p.b*240+p.a]=std::string(t);colors[p.b*240+p.a]=st.foreground;int w=int(t.size())*st.font.w;assert(p.a>=0&&p.a+w<=240&&p.b>=0&&p.b+st.font.h<=320);if(w)fill_rectangle({p.a,p.b,w,st.font.h},st.background);
  if(quick&&p.b>=0&&p.b<32){int right=p.a<81?81:p.a<158?158:236;assert(p.a+w<=right&&st.font.w==5&&st.font.h==8);}
  if(p.b>=244&&p.b<276){int right=p.a<81?81:p.a<158?158:236;assert(p.a+w<=right&&st.font.w==5&&st.font.h==8);}}
};
enum class KeyEvent{Select,Left,Right,Up,Down};
using EncoderEvent=int;
struct TouchEvent{enum class Type{Start,Move,End};Type type;Point point;};
struct Widget{
 Widget()=default;explicit Widget(Rect q):r(q){}
 virtual ~Widget()=default;virtual bool on_key(KeyEvent){return false;}virtual bool on_encoder(EncoderEvent){return false;}virtual bool on_touch(TouchEvent){return false;}
 virtual void on_show(){}virtual void on_hide(){}virtual void on_focus(){}virtual void on_blur(){}virtual void paint(Painter&){}
 void set_parent_rect(Rect q){r=q;}Rect screen_rect()const{return r;}
 void set_focusable(bool){}void set_dirty(){d=true;}bool dirty()const{return d;}
 void focus(){if(!f){f=true;on_focus();set_dirty();}}bool has_focus()const{return f;}Widget* parent(){return owner;}Widget* owner=nullptr;
 const Style& style()const{return st;}bool d=false,f=false;Rect r{};Style st{{},{0},{0}};
};
struct View:Widget{void paint(Painter&p)override{p.fill_rectangle(screen_rect(),style().background);}};
unsigned now=0;unsigned chTimeNow(){return ++now;}
'''
pre+=cut('namespace pal {','#include "spectrum_wire.hpp"')
pre+=cut('static F10E_UI_ATTR std::string_view local_view','// One shared literal-to-view conversion')
pre+=cut('static F10E_UI_ATTR void draw_literal','// Raw cache and record writes')
pre+=cut('static __attribute__((noipa)) void accumulate_delta','class SpectrumPlot')
plot=cut('class SpectrumPlot final:public Widget {','// Single button implementation')
setup_class='class M4LabView;\n'+cut('class SetupGrid final:public Widget {','class M4LabView final : public View')
setup_owner=r"""
enum class LabState { Cold, Live, Error, Stopped };
struct M4LabView:View {
 enum class State{Cold,Error};
 // Same state accessed by the actual SET widget and edit handler. All receiver/storage methods are inert sentinels.
 neptun_a05::SetupCursor setup_cursor_{};int setup_delta_=0;bool setup_select_=false,setup_=true,live_running_=false,record_open_=false,hold_=false;
 neptun_config::Channel channel_{},captured_config_{};neptun_a05::Markers markers_{};neptun_cal::Reference reference_{};SpectrumPlot plot{};
 SetupGrid setup_grid{*this};int setup_result=0,frame_line=0,marks=0,invalidations=0,refreshes=0;
 LabState state_=LabState::Cold;
 void setup_queue(int d);void edit_setup(int d,bool select,int32_t number=-1);
 void mark_settings_dirty(){++marks;}void invalidate_measurement(const neptun_config::Channel&){++invalidations;}
 void setup_refresh(){++refreshes;}
};
static void text_literal(int&,const char*){}
"""
setup_methods=cut('void SetupGrid::reset(){','static F10E_STORAGE_ATTR unsigned csv_neighbor')+cut('F10E_UI_ATTR void M4LabView::edit_setup','// Share the exact filename template')

tail=r'''
bool contains(const Painter& p,int y,const char* s){
 for(const auto& l:p.lines)if(l.first/240==y&&l.second.find(s)!=std::string::npos)return true;
 return false;
}
int main(){
 SpectrumPlot plot;Painter painter;
 neptun_config::Channel c;c.start_khz=100000;c.stop_khz=101000;
 plot.set_channel(c);plot.paint(painter);
 assert(contains(painter,48,"200kHz")&&contains(painter,48,"Y~20dB/div"));assert(painter.colors.at(48*240+90)==pal::success);
 for(unsigned i=1;i<5;++i){assert(neptun_a05::vertical_grid(41*i));assert(neptun_a05::screen_begin(41*i)==46*i);}
 // Pixel oracle with an empty graph: square cell intersections, then background.
 for(unsigned grid=1;grid<4;++grid){
   assert(portapack::display.pixels[(58+grid*46)*240+10]==pal::divider);
   assert(portapack::display.pixels[(58+grid*46+1)*240+10]==pal::bg);
   assert(portapack::display.pixels[60*240+5+grid*46]==pal::divider);
 }

 auto d=c;d.start_khz+=100;d.stop_khz+=100;
 plot.set_channel(d);
 plot.message(1,"CSV DIR ERR");
 for(unsigned i=0;i<121;++i)plot.paint(painter);
 // Old F17.8b indefinitely hides normal status even if no job exists.
 assert(!contains(painter,32,"OLD TRACE / WAIT")&&contains(painter,40,"CSV DIR ERR"));
 #ifndef OLD
 // Accepted operation explicitly arms preview. Header/status still visible.
 plot.wait_for_data();plot.message(1,"READ 25%");plot.paint(painter);
 assert(contains(painter,32,"OLD TRACE / WAIT")&&contains(painter,40,"READ 25%"));
 plot.invalidate();plot.paint(painter);
 assert(!contains(painter,32,"OLD TRACE / WAIT")&&contains(painter,40,"READ 25%"));
 plot.message(1,"");
 // Actual complete renderer: exact archive source and incremental reference
 // replacement must reproduce graph pixels of the same full reference draw.
 neptun_a05::SavedTrace a{},b{};
 const unsigned rate=neptun_config::sample_rate(d);
 neptun_khz::Grid g{};assert(neptun_khz::csv_grid(g,d,rate,false));
 assert(a.configure(g,d.start_khz,d.stop_khz));a.config=d;a.rate=rate;a.valid=true;
 uint8_t bins[256];for(unsigned i=0;i<256;++i)bins[i]=i%81;assert(a.project_tile(0,bins,256));
 b=a;b.clear_levels();for(unsigned i=0;i<256;++i)bins[i]=(i*17u)%81;assert(b.project_tile(0,bins,256));
 plot.reference_trace(&a,3);plot.paint(painter);plot.reference_trace(&b,7);plot.paint(painter);
 auto incremental=portapack::display.pixels;
 plot.invalidate();plot.paint(painter);auto full=portapack::display.pixels;unsigned violet=0;for(auto px:full)violet+=px==Color::RGB(0xB892FF);assert(violet>0);
 // Compare only the graph; glyph adapter writes background only and stores labels.
 for(unsigned y=59;y<242;++y)for(unsigned x=5;x<235;++x)assert(incremental[y*240+x]==full[y*240+x]);
 #endif
 // Marker rows are contiguous and distinct from muted status information.
 neptun_a05::Markers m;m.mode=31;m.level=-71;m.level2=-52;
 plot.set_markers(m);plot.message(1,"HOLD / RF OFF");plot.invalidate();
 painter.lines.clear();painter.colors.clear();plot.paint(painter);
 assert(contains(painter,40,"D ")&&contains(painter,48,"H D 19dB")&&contains(painter,56,"HOLD / RF OFF"));
 assert(!contains(painter,48,"H1 -71")&&!contains(painter,48,"H2 -52"));
 assert(contains(painter,264,"H1:")&&contains(painter,264,"H2:"));
 assert(painter.colors.at(40*240+5)==pal::time&&painter.colors.at(48*240+5)==pal::time&&painter.colors.at(56*240+5)==pal::muted);
 // An explicit unavailable data source must not produce an old auto marker value.
 plot.reference_trace(nullptr);plot.clear();plot.message(0,"RX NO DATA");plot.invalidate();
 painter.lines.clear();painter.colors.clear();plot.paint(painter);
 assert(contains(painter,32,"RX NO DATA")&&contains(painter,40,"--dB"));
 assert(painter.colors.at(32*240+5)==pal::danger);
 plot.set_depth(61);plot.invalidate();painter.lines.clear();plot.paint(painter);
 assert(contains(painter,20,"61"));


 // Actual quick drawer: every cell boundary and all 12 focus/edit routes.
 using namespace neptun_a05;
 constexpr unsigned fields[]={0,1,9,8,15,7,3,2,17,18,19,24};
 unsigned hits[12]{};
 for(int y=0;y<276;++y)for(int x=0;x<232;++x){unsigned hit=quick_hit(x,y);
   unsigned expected=y<32?unsigned(y/16*3+(x>=154?2:x>=77?1:0)):y>=244?unsigned(6+(y-244)/16*3+(x>=154?2:x>=77?1:0)):12;
   assert(hit==expected);if(hit<12)++hits[hit];}
 for(unsigned i=0;i<12;++i){assert(hits[i]==quick_width(i)*16&&visible_quick_field(i,m)==fields[i]);
   const int x=4+int(quick_x(i)+quick_width(i)-1),y=int(quick_y(i)+15);
   assert(plot.on_touch({TouchEvent::Type::Start,{x,y}}));assert(plot.on_touch({TouchEvent::Type::End,{x,y}}));assert(plot.quick_id()==fields[i]&&plot.take_edit());}
 for(unsigned i=0;i<12;++i){assert(plot.on_key(KeyEvent::Right));assert(plot.quick_id()==fields[i]);}
 auto max=d;max.start_khz=7099999;max.stop_khz=7100000;max.step_khz=1000000;
 plot.set_channel(max);plot.set_depth(80);plot.invalidate();painter.lines.clear();plot.paint(painter);
 assert(contains(painter,0,"START:")&&contains(painter,8,"7099.999")&&contains(painter,0,"END:")&&contains(painter,0,"STEP:")&&contains(painter,0,"MHz"));
 assert(contains(painter,16,"CTR:")&&contains(painter,24,"7099.9995")&&contains(painter,16,"SPAN:")&&contains(painter,16,"kHz")&&contains(painter,20,"YdBFS:"));
 assert(contains(painter,64,"0.2kHz")&&painter.colors.at(64*240+90)==pal::success);
 assert(contains(painter,248,"VGA:")&&contains(painter,248,"LNA:"));

 // Real SET entry through stock-style cursor, select, touch, and encoder into the actual edit handler.
 M4LabView owner;Painter sp;sp.quick=false;auto& sg=owner.setup_grid;sg.focus();sg.reset();
 for(unsigned i=0;i<10;++i)assert(sg.on_key(KeyEvent::Right));
 assert(owner.setup_cursor_.field()==25);sg.paint(sp);
 assert(contains(sp,144,"WF PALETTE")&&contains(sp,144,"CLASSIC"));
 assert(sg.on_key(KeyEvent::Select)&&owner.setup_select_);owner.setup_select_=false;owner.edit_setup(0,true);
 assert(!owner.plot.waterfall_classic()&&!owner.marks&&!owner.invalidations);sp.lines.clear();sg.paint(sp);assert(contains(sp,144,"NEPTUN"));
 assert(sg.on_encoder(1)&&owner.setup_delta_==1);owner.edit_setup(owner.setup_delta_,false);owner.setup_delta_=0;assert(owner.plot.waterfall_classic());
 owner.hold_=true;assert(sg.on_touch({TouchEvent::Type::Start,{5,151}}));assert(sg.on_touch({TouchEvent::Type::End,{5,151}}));assert(owner.setup_select_);owner.setup_select_=false;owner.edit_setup(0,true);
 assert(!owner.plot.waterfall_classic()&&owner.hold_&&!owner.marks&&!owner.invalidations&&!owner.refreshes);
 // Exhaustive SET geometry includes only the one new palette row; no old fields removed.
 const unsigned setup_expected[]={4,5,6,10,16,20,21,22,23,11,25};
 for(unsigned i=0;i<11;++i){using C=SetupCursor;assert(C::field_at(i)==setup_expected[i]);assert(C::hit(C::right(i)?116:0,C::row(i)*16)==i);}
 // Exact five-color painter equivalence: legacy generic vs compact flags.
 {using namespace neptun_a05;uint32_t seed=0x196126;auto rnd=[&](){seed=seed*1664525u+1013904223u;return seed;};
  const Color same_ink[]={pal::bg,pal::divider,Color::RGB(0xB892FF),pal::accent,pal::time,pal::time,pal::time,pal::time,pal::time};
  for(unsigned k=0;k<12000;++k){
   const unsigned h=16+rnd()%169;
   auto run=[&](){ColumnRun r;r.reset();if(rnd()%5){auto a=rnd()%h,b=rnd()%h;r.add(std::min(a,b),std::max(a,b));}return r;};
   const auto old=run(),live=run(),ref=run();const bool full=rnd()&1,vertical=rnd()%4==0,prior_vertical=rnd()%4==0,vgrid=rnd()&1,ref_top=rnd()&1,have_ref=rnd()&1;
   auto mark=[&](){return rnd()%4?rnd()%h:255u;};
   const unsigned a=mark(),b=mark(),c=mark(),d=mark(),t=mark(),u=mark();
   auto old_dirty=dirty_rows(old,live,h,full,prior_vertical,vertical,a,b,t,u);dirty_h2(old_dirty,h,c,d);
   const uint32_t oldflags=unsigned(prior_vertical)|(a<<8)|(c<<16)|(t<<24),flags=unsigned(vertical)|(b<<8)|(d<<16)|(u<<24);
   auto now_dirty=dirty_compact(old,live,h,full,oldflags,flags);
   assert(old_dirty.same(now_dirty));
   std::array<Color,208> x{},y{};for(unsigned n=0;n<x.size();++n)x[n]=y[n]=Color::RGB(0x102030);
   paint_column(x.data(),same_ink,old_dirty,live,have_ref?&ref:nullptr,h,vgrid,vertical,b,d,u,false,ref_top);
   paint_column_compact(y.data(),same_ink,now_dirty,live,have_ref?&ref:nullptr,h,flags|(vgrid?2u:0u)|(ref_top?4u:0u));
   assert(x==y);
  }
  // Reproduce old geometry overdraw precondition and prove its rejection:
  // old taller REF run must not extend a new full graph dirty window.
  ColumnRun old_ref,new_ref,span;old_ref.reset();new_ref.reset();span.reset();old_ref.add(0,180);new_ref.add(10,50);span.add(0,60);
  auto unsafe=span;dirty_runs(unsafe,old_ref,new_ref);assert(unsafe.hi==180&&unsafe.hi>=61);
  assert(span.hi==60); // final full path skips old REF merge; existing clamp remains.
 }
 // Actual new scroll UI: one pending completed row, GRAM retains all visible real rows.
 using W=neptun_a05::WaterfallHistory;
 static_assert(sizeof(W)<=32*W::stride+16);
 // FIFO overflow is deliberately bounded and discards oldest unpainted,
 // never duplicates or invents data.
 {W q;neptun_khz::Column cols[205]{};for(unsigned f=1;f<=40;++f){
   for(unsigned x=0;x<205;++x){cols[x].valid=true;cols[x].generation=f;cols[x].level=f+x%31;}
   assert(q.push(cols,f)&&!q.push(cols,f));
 }
 for(unsigned f=9;f<=40;++f){const auto* row=q.line();assert(row);for(unsigned x=0;x<205;++x)
   assert(W::sample(row,x)==1+(f+x%31)*14/80);q.painted();}
 assert(!q.line());}
 M4LabView ui_owner;Widget ancestor;Painter wp;auto& w=ui_owner.plot;
 ui_owner.r={0,0,240,304};ui_owner.owner=&ancestor;w.owner=&ui_owner;
 neptun_a05::Markers off{};off.mode=0;w.set_channel(d);w.set_markers(off);w.message(1,"");
 const unsigned classic[]={0x000000,0x081838,0x103070,0x1248A0,0x0068D0,0x0097D8,0x00BEB5,0x00AA62,0x16CD37,0x75DD00,0xC7E000,0xFFF000,0xFFB800,0xFF7300,0xFF3000,0xF00020};
 auto& lcd=portapack::display;
 using Row=std::array<Color,230>;std::vector<Row> expected;
 auto check=[&](){
    assert(lcd.scrolling);
    for(int y=lcd.top;y<lcd.bottom;++y)for(int x=0;x<230;++x){
        unsigned age=(y-lcd.top)/2;Color want=age<expected.size()?expected[age][x]:pal::bg;
        if(!(lcd.visual(x+5,y)==want)){fprintf(stderr,"WF mismatch y=%d x=%d top=%d bottom=%d pos=%d rows=%zu scrolls=%u sets=%u got=%u want=%u\n",y,x,lcd.top,lcd.bottom,lcd.pos,expected.size(),lcd.scrolls,lcd.sets,lcd.visual(x+5,y).x,want.x);assert(false);}
    }
 };
 unsigned pending=0;auto feed=[&](unsigned f,bool paint_now=true){
    for(unsigned i=0;i<256;++i)bins[i]=uint8_t((i*3+f*7)%81);
    for(unsigned i=0;i<g.count;++i)assert(w.trace().accept(i,bins,256));
    assert(w.trace().complete());
    // Independent color oracle from the actual accepted synthetic graph.
    Row row{};const auto gen=w.trace().generation();
    for(unsigned x=0;x<230;++x){
      unsigned col=0;while(col+1<205&&(col+1)*230/205<=x)++col;
      const auto& c=w.render_.columns[col];
      const unsigned v=c.valid&&c.generation==gen&&c.level<=80?1+unsigned(c.level)*14/80:0;
      row[x]=Color::RGB(classic[v]);
    }
    expected.insert(expected.begin(),row);
    if(expected.size()>unsigned((lcd.bottom-lcd.top)/2))expected.pop_back();
    unsigned scrolls=lcd.scrolls,sets=lcd.sets;
    w.waterfall_frame();w.waterfall_frame();w.live_changed();++pending;if(!paint_now)return;w.paint(wp);
    assert(lcd.scrolls==scrolls+pending&&lcd.sets==sets);pending=0;
    check();
    scrolls=lcd.scrolls;w.paint(wp);assert(scrolls==lcd.scrolls);check();
 };
 // WATERFALL: entire 184 px is 92 real 2px rows. Test second wrap too.
 w.next_view();w.paint(wp);assert(lcd.top==58&&lcd.bottom==242&&lcd.pos==0);
 assert(contains(wp,48,"200kHz/div")&&!contains(wp,48,"Y~"));
 assert(w.configure_trace(g));
 for(unsigned f=1;f<=185;++f){feed(f,f%3==0||f==185);if(f<185)assert(w.trace().begin_pass());}
 assert(expected.size()==92);
 // No new scroll on HOLD or parent-only dirty redraw.
 w.trace().freeze();auto oldscroll=lcd.scrolls,oldsets=lcd.sets;
 w.waterfall_frame();w.paint(wp);assert(lcd.scrolls==oldscroll);check();
 // Moving M1 via touch uses true frequency x mapping; ticks outside GRAM.
 neptun_a05::Markers marks=off;marks.mode=2;
 neptun_khz::set_screen_marker(d,marks,0,51);w.set_markers(marks);w.paint(wp);
 assert(lcd.visual(5+int(neptun_a05::screen_begin(51)),57)==pal::time);
 assert(lcd.scrolls==oldscroll&&lcd.sets==oldsets);check();
 w.quick_index_=8;assert(w.on_touch({TouchEvent::Type::Start,{110,100}}));
 assert(w.take_column()==neptun_a05::data_column(105));
 neptun_khz::set_screen_marker(d,marks,0,100);w.set_markers(marks);w.paint(wp);
 assert(lcd.visual(5+int(neptun_a05::screen_begin(51)),57)==pal::divider);
 assert(lcd.visual(5+int(neptun_a05::screen_begin(100)),57)==pal::time);
 assert(lcd.scrolls==oldscroll&&lcd.sets==oldsets);check();
 w.set_markers(off);w.paint(wp);assert(lcd.scrolls==oldscroll);check();
 // Real stock full-parent painter already cleared app GRAM; reset once.
 ui_owner.d=true;ui_owner.paint(wp);w.paint(wp);ui_owner.d=false;
 expected.clear();assert(lcd.scrolls==oldscroll&&lcd.sets==oldsets+1&&lcd.pos==0);check();
 // True mode/geometry change clears GRAM. COMBINED uses exactly 122 px /61 rows.
 w.next_view();w.paint(wp);expected.clear();assert(lcd.top==120&&lcd.bottom==242&&lcd.pos==0);check();
 assert(w.configure_trace(g));
 for(unsigned f=1;f<=125;++f){feed(f,f%4==0||f==125);if(f<125)assert(w.trace().begin_pass());}
 assert(expected.size()==61);w.trace().freeze();
 // Static archives don't fabricate temporal rows; archive overlay temporarily
 // changes effective view but prior selection is retained and restored.
 w.archive_view(true);assert(!lcd.scrolling);w.paint(wp);assert(!lcd.scrolling&&w.waterfall_.mode()==2);
 assert(w.restore_hold(a,d));w.paint(wp);assert(!lcd.scrolling);
 w.archive_view(false);w.paint(wp);expected.clear();assert(lcd.scrolling&&lcd.top==120&&lcd.bottom==242&&lcd.pos==0);check();
 // Actual successful stopped reference publication is shown as a spectrum,
 // rather than returning to a blank full-waterfall. No fabricated rows.
 w.reference_trace(&a,3,true);w.paint(wp);assert(!lcd.scrolling&&w.waterfall_.mode()==2);
 unsigned violet_archive=0;for(auto px:lcd.pixels)violet_archive+=px==Color::RGB(0xB892FF);assert(violet_archive>0);
 w.reference_trace(nullptr);w.paint(wp);assert(lcd.scrolling&&lcd.pos==0);expected.clear();check();
 // External ancestor clears GRAM; owning view releases scroll before repaint.
 ancestor.d=true;ui_owner.d=true;wp.fill_rectangle({0,0,240,304},pal::bg);ui_owner.paint(wp);w.paint(wp);ui_owner.d=false;ancestor.d=false;assert(lcd.scrolling&&lcd.pos==0);check();
 // Hide/keypad/destructor ownership is bounded and idempotent.
 w.keypad_begin();assert(!lcd.scrolling);w.keypad_end();w.paint(wp);assert(lcd.scrolling);
 w.on_hide();assert(!lcd.scrolling);auto disables=lcd.disables;w.on_hide();assert(lcd.disables==disables);
 w.on_show();w.paint(wp);assert(lcd.scrolling);w.release_scroll();assert(!lcd.scrolling);
 // All optional marker-row geometries: FULL/COMBINED width stays truthful.
 for(unsigned extra=0;extra<3;++extra){
   neptun_a05::Markers m=off;m.mode=extra==0?0:extra==1?6:30;
   w.set_markers(m);w.paint(wp);
   const int t=58+int(extra)*8,total=184-int(extra)*8,h=61-int(extra)*2;
   assert(lcd.top==t+h+1&&lcd.bottom==242&&lcd.bottom-lcd.top==total-h-1&&lcd.pos==0);
   w.next_view();w.paint(wp);assert(!lcd.scrolling);
   w.next_view();w.paint(wp);assert(lcd.top==t&&lcd.bottom-lcd.top==total&&lcd.pos==0);
   w.next_view();w.paint(wp);
 }w.release_scroll();

 assert(lcd.offset==unsigned(lcd.target.w*lcd.target.h));
 printf("F179D actual scroll UI true 92/61 rows, two wraps, dirty full parent reset/HOLD/marker touches, archive/keypad/hide ownership PASS\n");

}
'''
with tempfile.TemporaryDirectory() as td:
 include_lane=lane
 if old:
  archive=subprocess.check_output(['git','archive','31fc2bfbed2c824edf85bc4e12fa673cbb4dd90d',*['neptun_hackrf_sdk/a05_spectrum_f6', 'neptun_hackrf_sdk/p07a', 'neptun_hackrf_sdk/a04_f3', 'neptun_hackrf_sdk/a04_f7_target', 'neptun_hackrf_sdk/a04_f7']],cwd=lane.parent.parent)
  with tarfile.open(fileobj=io.BytesIO(archive),mode='r:') as z:z.extractall(td,filter='data')
  include_lane=Path(td)/'neptun_hackrf_sdk/a05_spectrum_f6'
 p=Path(td)/'test.cpp';p.write_text(pre+"\n#define private public\n"+plot+"\n#undef private\n"+setup_class+setup_owner+setup_methods+tail)
 for flags in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
    out=Path(td)/'test'
    subprocess.run(['g++','-std=c++17','-I'+str(include_lane),'-I'+str(include_lane.parent/'p07a'),'-I'+str(include_lane.parent/'a04_f3'),'-I'+str(include_lane.parent/'a04_f7_target'),'-I'+str(include_lane.parent/'a04_f7'),*flags,*(['-DOLD'] if old else []),str(p),'-o',str(out)],check=True)
    res=subprocess.run([str(out)],capture_output=True,text=True)
    print(res.stdout,end='');print(res.stderr,end='')
    if old:
        assert res.returncode==-6 and '!contains(painter,32,"OLD TRACE / WAIT")&&contains(painter,40,"CSV DIR ERR")' in res.stderr, 'old F17.8b did not reproduce the specified defect'
        print('REJECTED exact F17.8b A11 negative control correctly fails')
    else:res.check_returncode()

# Exact historical C history implementation is the negative control.
with tempfile.TemporaryDirectory() as td:
 p=Path(td); old_header=subprocess.check_output(['git','show','d9ecfcabfb03793c6c56361ce3c3283166b3b1d0:neptun_hackrf_sdk/a05_spectrum_f6/waterfall_history.hpp'],cwd=lane,text=True); (p/'old.hpp').write_text(old_header)
 (p/'old.cpp').write_text(r''' #include <cstdint>
 #include <cassert>
 namespace neptun_khz { constexpr unsigned columns=205;struct Column{bool valid;uint32_t generation;unsigned level;};}
 #include "old.hpp"
 int main(){neptun_a05::WaterfallHistory h;neptun_khz::Column c[205]{};for(unsigned f=1;f<=100;++f){for(auto& x:c)x={true,f,50};assert(h.push(c,f));}assert(h.line(31));assert(h.line(32));}
 ''')
 subprocess.run(['g++','-std=c++17',str(p/'old.cpp'),'-o',str(p/'old')],check=True)
 neg=subprocess.run([str(p/'old')],capture_output=True,text=True)
 assert neg.returncode==-6 and 'h.line(32)' in neg.stderr
 print('Historical C negative: exact old 32-row storage fails 33rd genuine row')
