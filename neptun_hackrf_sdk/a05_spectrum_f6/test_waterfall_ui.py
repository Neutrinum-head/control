"""Host/UBSan exercise of actual F17.8 experimental display-only waterfall methods."""
from pathlib import Path
import os, subprocess, tempfile
base=Path(__file__).resolve().parent
source=(base/'main.cpp').read_text()
start=source.index('    __attribute__((noipa)) void waterfall_frame()')
end=source.index('    struct HeaderPaint',start)
methods=source[start:end]
publication=source[source.index("F10E_UI_ATTR void M4LabView::show_frame"):source.index("void M4LabView::shutdown_owned")]
prefix=r'''
#include <cassert>
#include <cstdlib>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
namespace neptun_config_wire {constexpr unsigned offset=432;}
#include "csv_wire.hpp"
#include "native_ui.hpp"
#include "native_setup_cursor.hpp"
#include "waterfall_history.hpp"
using W=neptun_a05::WaterfallHistory;
struct Color{
    uint16_t v{};
    static constexpr Color RGB(unsigned x){return Color{uint16_t(((x>>8)&0xf800)|((x>>5)&0x07e0)|((x>>3)&0x001f))};}
};
namespace pal{
constexpr Color bg=Color::RGB(0x000000),muted=Color::RGB(0xA0A8B0),selection=Color::RGB(0x23466A),
   accent=Color::RGB(0x55D6ED),primary=Color::RGB(0xF0F0F0);
}
struct Rect{int x,y,w,h;};
struct Point{int x,y;};
struct Style{int font;Color background,foreground;};
struct Painter{unsigned draws=0;Point label{};std::string text;};
static void draw_literal(Painter& p,Point pt,const Style&,const char* s){++p.draws;p.label=pt;p.text=s;}
namespace portapack{
struct MockDisplay{
    Rect r{}; unsigned starts=0,streams=0;
    std::vector<uint16_t> pixels;
    void start_pixels(Rect q){
        assert(q.x>=0&&q.y>=0&&q.x+q.w<=240&&q.y+q.h<=320);
        assert(q.w==230&&q.h==int(W::rows*W::row_height));
        ++starts;r=q;pixels.clear();
    }
    void stream_pixels(const Color* p,unsigned n){
        assert(n==230&&pixels.size()+n<=unsigned(r.w*r.h));++streams;
        for(unsigned i=0;i<n;++i)pixels.push_back(p[i].v);
    }
} display;
}
struct Plot{
    struct MockTrace{bool completed=false;uint32_t gen=0;bool complete()const{return completed;}uint32_t generation()const{return gen;}}trace_;
    struct Buffers{neptun_khz::Column columns[205]{};Color column_buf[230]{};}render_;
    W waterfall_{};
    Style style()const{return {8,pal::bg,pal::primary};}
'''
tail=r'''
};
struct M4LabView{
    Plot plot;
    unsigned seq_=0,gaps_=0;
    struct FrameLine{void set(std::string_view){}}frame_line;
    void show_frame(uint32_t);
};
#define F10E_UI_ATTR
static void six_digits(char*,unsigned){}
''' + publication + r'''
int main(){
    M4LabView view;Plot& p=view.plot;Painter painter;auto& history=p.waterfall_;auto& lcd=portapack::display;
    unsigned checks=0;
    assert(!history.enabled()&&!history.dirty()&&history.line(0)==nullptr);
    p.trace_={true,1};p.waterfall_frame();assert(history.line(0)==nullptr);
    history.toggle();assert(history.enabled()&&history.dirty());p.trace_={false,1};
    p.waterfall_frame();assert(history.line(0)==nullptr);
    p.paint_waterfall(painter,5,164,true);
    assert(lcd.starts==1&&lcd.streams==32&&painter.draws==1&&painter.text=="WF -80..0 dBFS | NEW ^");
    for(auto v:lcd.pixels){assert(v==0);++checks;}
    p.paint_waterfall(painter,5,164,false);assert(lcd.starts==1);
    const unsigned palette[]={0x000000,0x101B29,0x16263A,0x1C3049,0x23405D,0x23466A,
      0x285B7E,0x326D91,0x377EA3,0x4295B7,0x48ADC7,0x50BED7,0x55D6ED,0x92DEEB,0xBEE8ED,0xF0F0F0};
    auto val=[](unsigned g,unsigned x){return (g+3*x)%11==0?0u:1u+((g*13+x*7)%81u)*14u/80u;};
    for(unsigned frame=1;frame<=65;++frame){
        for(unsigned x=0;x<205;++x){auto& c=p.render_.columns[x]; c.generation=frame;c.valid=(frame+3*x)%11!=0;c.level=(frame*13+x*7)%81u;}
        p.trace_={false,frame};p.waterfall_frame();assert(!history.dirty());
        p.trace_.completed=true;view.show_frame(0);assert(history.dirty());
        for(unsigned age=0;age<16;++age)for(unsigned x=0;x<205;++x){
            assert(W::sample(history.line(age),x)==(age<frame?val(frame-age,x):0));++checks;
        }
        const auto n=lcd.starts;
        p.paint_waterfall(painter,5,164,false);assert(!history.dirty()&&lcd.starts==n+1&&lcd.pixels.size()==7360);
        for(unsigned y=0;y<32;++y)for(unsigned x=0;x<230;++x){
            unsigned col=0;while(col+1<205&&(col+1)*230/205<=x)++col;
            unsigned age=y/2;const unsigned v=age<frame?val(frame-age,col):0;
            assert(lcd.pixels[y*230+x]==Color::RGB(palette[v]).v);++checks;
        }
        // Same completed-frame callback and idle repaint must not append.
        p.waterfall_frame();assert(!history.dirty());
        p.paint_waterfall(painter,5,164,false);assert(lcd.starts==n+1);
        // A full redraw on HOLD displays the same rows, not a new sample.
        auto prior=lcd.pixels;p.trace_.completed=false;
        p.paint_waterfall(painter,5,164,true);assert(lcd.pixels==prior);
    }
    // Explicit clear on channel/view replacement; history contains no file fallback.
    history.clear();assert(history.line(0)==nullptr);p.paint_waterfall(painter,5,164,false);
    for(auto v:lcd.pixels){assert(v==0);++checks;}
    // Invalid generation, missing points and clipped out-of-contract values.
    for(auto& c:p.render_.columns){c.valid=true;c.level=80;c.generation=17;}
    p.render_.columns[2].generation=18;p.render_.columns[3].level=81;
    p.trace_={true,17};p.waterfall_frame();
    assert(W::sample(history.line(0),1)==15&&W::sample(history.line(0),2)==0&&W::sample(history.line(0),3)==0);
    history.toggle();p.waterfall_frame();assert(history.line(0)==nullptr&&!history.enabled());
    history.toggle();assert(history.enabled()&&history.line(0)==nullptr);
    // New SET item has an unambiguous touch area without moving MANUAL CAL.
    using C=neptun_a05::SetupCursor;
    assert(C::count==11&&C::field_at(C::hit(150,112))==11&&C::field_at(C::hit(150,128))==12);
    assert(!strcmp(neptun_a05::setup_label(10),"WATERFALL"));
    for(int y=0;y<int(C::height);++y)for(int x=0;x<int(C::width);++x){
       const unsigned i=C::hit(x,y);assert(i<C::count&&C::row(i)==unsigned(y)/16);++checks;
    }
    // Every supported plot layout retains visible spectrum and waterfall bounds.
    for(unsigned deltas=0;deltas<=2;++deltas){
        const int top=50+int(deltas+1)*16,full_h=276-top-66;
        const int graph_h=full_h-W::panel_height;
        assert(graph_h>=16&&graph_h<=208);
        const int legend=top+graph_h+1;
        assert(legend+16+32==210);
        ++checks;
    }
    printf("WATERFALL DISPLAY HOST/UBSAN PASS: %u checks, 65 complete graph rows, ring wrap, invalid samples, HOLD, clear, exact 230x32 pixels, menu\n",checks);
}
'''
sdk=os.environ.get("NEPTUN_UI_HEADERS")
includes=['-I'+str(base)]
if sdk: includes+=['-I'+sdk]
else: includes+=['-I'+str(base.parent/'p07a'),'-I'+str(base.parent/'a04_f3')]
with tempfile.TemporaryDirectory() as t:
    f=Path(t)/'wf.cpp';f.write_text(prefix+methods+tail)
    for flags in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
        exe=Path(t)/'wf'
        subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',*flags,*includes,str(f),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
