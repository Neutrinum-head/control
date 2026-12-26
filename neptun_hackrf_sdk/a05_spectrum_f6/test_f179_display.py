"""Compile the entire actual SpectrumPlot (not a copied paint branch)
against a display framebuffer adapter. --old deliberately fails A11."""
from pathlib import Path
import subprocess,tempfile,sys,tarfile,io
lane=Path(__file__).resolve().parent
old=False
s=(subprocess.check_output(['git','show','31fc2bfbed2c824edf85bc4e12fa673cbb4dd90d:neptun_hackrf_sdk/a05_spectrum_f6/main.cpp'],cwd=lane,text=True) if old else (lane/'main.cpp').read_text())
def cut(a,b):return s[s.index(a):s.index(b,s.index(a))]
pre=r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <string>
#include <string_view>
#include <map>
#include <array>
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
namespace neptun_config_wire {constexpr unsigned offset=432;}
#include "csv_wire.hpp"
#include "native_ui.hpp"
#include "manual_cal.hpp"
#include "waterfall_history.hpp"
#include "measurement.hpp"
#define F10E_UI_ATTR
struct Color{uint16_t x;static constexpr Color RGB(unsigned x){return {uint16_t(((x>>8)&0xf800)|((x>>5)&0x7e0)|((x>>3)&31))};}bool operator==(const Color& b)const{return x==b.x;}};
struct Point{int a,b;int x()const{return a;}int y()const{return b;}};
struct Rect{int x,y,w,h;int left()const{return x;}int top()const{return y;}int width()const{return w;}int height()const{return h;}};
struct Font{int char_width()const{return 8;}};
struct Style{Font font;Color background,foreground;};
using Canvas=std::array<Color,240*320>;
struct Display{
 Canvas pixels{};Rect target{};unsigned offset=0,starts=0;
 void start_pixels(Rect r){target=r;offset=0;++starts;}
 void stream_pixels(const Color* b,unsigned n){for(unsigned i=0;i<n;++i){unsigned p=offset++;int x=target.x+int(p%unsigned(target.w)),y=target.y+int(p/unsigned(target.w));assert(x>=0&&x<240&&y>=0&&y<320);pixels[y*240+x]=b[i];}}
};
namespace portapack {Display display;}
struct Painter{
 std::map<int,std::string> lines;std::map<int,Color> colors;
 void fill_rectangle(Rect r,Color c){for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x){assert(x>=0&&x<240&&y>=0&&y<320);portapack::display.pixels[y*240+x]=c;}}
 void draw_rectangle(Rect r,Color c){fill_rectangle({r.x,r.y,r.w,1},c);fill_rectangle({r.x,r.y+r.h-1,r.w,1},c);fill_rectangle({r.x,r.y,1,r.h},c);fill_rectangle({r.x+r.w-1,r.y,1,r.h},c);}
 void draw_string(Point p,const Style& st,std::string_view t){lines[p.b*240+p.a]=std::string(t);colors[p.b*240+p.a]=st.foreground;int w=int(t.size())*8;if(w&&p.a+w<=240&&p.b+16<=320)fill_rectangle({p.a,p.b,w,16},st.background);}
};
enum class KeyEvent{Select,Left,Right};
using EncoderEvent=int;
struct TouchEvent{enum class Type{Start,Move,End};Type type;Point point;};
struct Widget{
 virtual ~Widget()=default;virtual bool on_key(KeyEvent){return false;}virtual bool on_encoder(EncoderEvent){return false;}virtual bool on_touch(TouchEvent){return false;}
 virtual void on_show(){}virtual void on_focus(){}virtual void on_blur(){}virtual void paint(Painter&){}
 void set_parent_rect(Rect q){r=q;}Rect screen_rect()const{return r;}
 void set_focusable(bool){}void set_dirty(){d=true;}bool dirty()const{return d;}
 void focus(){f=true;}bool has_focus()const{return f;}Widget* parent(){return nullptr;}
 const Style& style()const{return st;}bool d=false,f=false;Rect r{};Style st{{},{0},{0}};
};
unsigned now=0;unsigned chTimeNow(){return ++now;}
'''
pre+=cut('namespace pal {','#include "spectrum_wire.hpp"')
pre+=cut('static F10E_UI_ATTR std::string_view local_view','// One shared literal-to-view conversion')
pre+=cut('static F10E_UI_ATTR void draw_literal','// Raw cache and record writes')
pre+=cut('static F10E_UI_ATTR unsigned format_number','class SpectrumPlot')
plot=cut('class SpectrumPlot final:public Widget {','// Single button implementation')
tail=r'''
bool contains(const Painter& p,int y,const char* s){
 for(const auto& l:p.lines)if(l.first/240==y&&l.second.find(s)!=std::string::npos)return true;
 return false;
}
int main(){
 SpectrumPlot plot;Painter painter;
 neptun_config::Channel c;c.start_khz=100000;c.stop_khz=101000;
 plot.set_channel(c);plot.paint(painter);
 auto d=c;d.start_khz+=100;d.stop_khz+=100;
 plot.set_channel(d);
 plot.message(1,"CSV DIR ERR");
 for(unsigned i=0;i<121;++i)plot.paint(painter);
 // Old F17.8b indefinitely hides normal status even if no job exists.
 assert(!contains(painter,32,"OLD TRACE / WAIT")&&contains(painter,48,"CSV DIR ERR"));
 #ifndef OLD
 // Accepted operation explicitly arms preview. Header/status still visible.
 plot.wait_for_data();plot.message(1,"READ 25%");plot.paint(painter);
 assert(contains(painter,32,"OLD TRACE / WAIT")&&contains(painter,48,"READ 25%"));
 plot.invalidate();plot.paint(painter);
 assert(!contains(painter,32,"OLD TRACE / WAIT")&&contains(painter,48,"READ 25%"));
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
 plot.invalidate();plot.paint(painter);auto full=portapack::display.pixels;
 // Compare only the graph; glyph adapter writes background only and stores labels.
 for(unsigned y=67;y<210;++y)for(unsigned x=5;x<235;++x)assert(incremental[y*240+x]==full[y*240+x]);
 #endif
 // Marker rows are contiguous and distinct from muted status information.
 neptun_a05::Markers m;m.mode=31;m.level=-71;m.level2=-52;
 plot.set_markers(m);plot.message(1,"HOLD / RF OFF");plot.invalidate();
 painter.lines.clear();painter.colors.clear();plot.paint(painter);
 assert(contains(painter,48,"D ")&&contains(painter,64,"H D 19dB")&&contains(painter,80,"HOLD / RF OFF"));
 assert(!contains(painter,64,"H1 -71")&&!contains(painter,64,"H2 -52"));
 assert(contains(painter,260,"H1:")&&contains(painter,260,"H2:"));
 assert(painter.colors.at(48*240+5)==pal::time&&painter.colors.at(64*240+5)==pal::time&&painter.colors.at(80*240+5)==pal::muted);
 // An explicit unavailable data source must not produce an old auto marker value.
 plot.reference_trace(nullptr);plot.clear();plot.message(0,"RX NO DATA");plot.invalidate();
 painter.lines.clear();painter.colors.clear();plot.paint(painter);
 assert(contains(painter,32,"RX NO DATA")&&contains(painter,48,"--dB"));
 assert(painter.colors.at(32*240+5)==pal::danger);
 plot.set_depth(61);plot.invalidate();painter.lines.clear();plot.paint(painter);
 assert(contains(painter,228,"61"));

 // Synthetic generic graph frames. No new collection operation or private source needed.
 using History=neptun_a05::WaterfallHistory;
 History ring;neptun_khz::Column cols[205]{};
 assert(sizeof(ring)==1656&&ring.mode()==0);
 for(unsigned f=1;f<=25;++f){
   for(unsigned x=0;x<205;++x){cols[x].valid=(f+x)%9!=0;cols[x].generation=f;cols[x].level=(f+x)%81;}
   assert(ring.push(cols,f)&&!ring.push(cols,f));
   for(unsigned k=0;k<3;++k)ring.next_view();
   assert(ring.mode()==0);
   for(unsigned age=0;age<16;++age)for(unsigned x=0;x<205;++x){unsigned expect=age<f&&(f-age+x)%9?1+((f-age+x)%81)*14/80:0;
     assert(History::sample(ring.line(age),x)==expect);}
 }
 ring.new_epoch();assert(ring.push(cols,25));assert(History::sample(ring.line(1),3)==History::sample(ring.line(0),3));
 ring.clear();assert(!ring.line(0)&&ring.mode()==0);
 SpectrumPlot w;Painter wp;neptun_a05::Markers off{};off.mode=0;w.set_channel(d);w.set_markers(off);w.message(1,"");
 assert(w.configure_trace(g));
 for(unsigned f=1;f<=20;++f){
   for(unsigned i=0;i<256;++i) bins[i]=uint8_t((i*3+f*7)%81);
   for(unsigned i=0;i<g.count;++i)assert(w.trace().accept(i,bins,256));
   assert(w.trace().complete());w.waterfall_frame();w.waterfall_frame();w.live_changed();w.paint(wp);
   if(f<20)assert(w.trace().begin_pass());
 }
 // Mode toggles don't clear the completed-frame history. Repeated repaint
 // and STOP/HOLD must neither append nor cause an unnecessary LCD transfer.
 w.next_view();w.paint(wp);auto wf=portapack::display.pixels;auto starts=portapack::display.starts;
 w.paint(wp);assert(starts==portapack::display.starts);
 w.trace().freeze();w.waterfall_frame();w.paint(wp);assert(starts==portapack::display.starts);
 w.next_view();w.paint(wp);w.next_view();w.paint(wp);w.next_view();w.paint(wp);
 for(unsigned y=83;y<210;++y)for(unsigned x=5;x<235;++x)assert(wf[y*240+x]==portapack::display.pixels[y*240+x]);

 // Independent pixel oracle for each layout. The source uses packed samples
 // and the native column mapping; the oracle decodes bytes and walks boundaries.
 const unsigned colors[]={0x000000,0x101B29,0x16263A,0x1C3049,0x23405D,0x23466A,
       0x285B7E,0x326D91,0x377EA3,0x4295B7,0x48ADC7,0x50BED7,0x55D6ED,0x92DEEB,0xBEE8ED,0xF0F0F0};
 auto check=[&](unsigned first,unsigned row_height){
    unsigned lit=0;
    for(unsigned y=0;y<16*row_height;++y)for(unsigned x=0;x<230;++x){
      unsigned col=0;while(col+1<205&&(col+1)*230/205<=x)++col;
      const auto* bytes=w.waterfall_.line(y/row_height);
      const unsigned color=bytes?(bytes[col/2]>>((col&1)*4))&15:0;
      assert(portapack::display.pixels[(first+y)*240+x+5]==Color::RGB(colors[color]));lit+=color!=0;
    }
    assert(lit>0);
 };
 for(unsigned extra=0;extra<3;++extra){
   auto marks=off;marks.mode=extra==0?0:extra==1?6:30;w.set_markers(marks);w.invalidate();w.paint(wp);
   check(82+16*extra,8-extra);assert(contains(wp,66+int(16*extra),"LIVE HIST"));
   w.next_view();w.paint(wp);check(178,2);
   w.next_view();w.paint(wp);w.next_view();w.paint(wp);
 }
 w.set_markers(off);w.invalidate();w.paint(wp);
 for(unsigned y=82;y<210;++y)for(unsigned x=5;x<235;++x)assert(wf[y*240+x]==portapack::display.pixels[y*240+x]);
 // Static archive restore is not a display publication and adds no frame.
 assert(w.restore_hold(a,d));w.paint(wp);
 for(unsigned y=83;y<210;++y)for(unsigned x=5;x<235;++x)assert(wf[y*240+x]==portapack::display.pixels[y*240+x]);
 // Different viewport has an empty history, not old time samples relabeled.
 auto changed=d;changed.start_khz+=100;changed.stop_khz+=100;w.set_quick_channel(changed);w.invalidate();w.paint(wp);
 for(unsigned y=83;y<210;++y)for(unsigned x=5;x<235;++x)assert(portapack::display.pixels[y*240+x]==pal::bg);
 printf("F179 synthetic ring, S/W/C actual plot paint, duplicate/idle, HOLD/CSV, viewport separation PASS\\n");

}
'''
with tempfile.TemporaryDirectory() as td:
 include_lane=lane
 if old:
  archive=subprocess.check_output(['git','archive','31fc2bfbed2c824edf85bc4e12fa673cbb4dd90d',*['neptun_hackrf_sdk/a05_spectrum_f6', 'neptun_hackrf_sdk/p07a', 'neptun_hackrf_sdk/a04_f3', 'neptun_hackrf_sdk/a04_f7_target', 'neptun_hackrf_sdk/a04_f7']],cwd=lane.parent.parent)
  with tarfile.open(fileobj=io.BytesIO(archive),mode='r:') as z:z.extractall(td,filter='data')
  include_lane=Path(td)/'neptun_hackrf_sdk/a05_spectrum_f6'
 p=Path(td)/'test.cpp';p.write_text(pre+"\n#define private public\n"+plot+"\n#undef private\n"+tail)
 for flags in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
    out=Path(td)/'test'
    subprocess.run(['g++','-std=c++17','-I'+str(include_lane),'-I'+str(include_lane.parent/'p07a'),'-I'+str(include_lane.parent/'a04_f3'),'-I'+str(include_lane.parent/'a04_f7_target'),'-I'+str(include_lane.parent/'a04_f7'),*flags,*(['-DOLD'] if old else []),str(p),'-o',str(out)],check=True)
    res=subprocess.run([str(out)],capture_output=True,text=True)
    print(res.stdout,end='');print(res.stderr,end='')
    if old:
        assert res.returncode==-6 and '!contains(painter,32,"OLD TRACE / WAIT")&&contains(painter,48,"CSV DIR ERR")' in res.stderr, 'old F17.8b did not reproduce the specified defect'
        print('REJECTED exact F17.8b A11 negative control correctly fails')
    else:res.check_returncode()
