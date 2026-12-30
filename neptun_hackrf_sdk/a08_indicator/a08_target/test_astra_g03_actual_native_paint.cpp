// Compile unchanged verbatim Meter::paint against a record-only mock Painter.
#include "meter_render.hpp"
#include <cassert>
#include <cstdio>
#include <string_view>
#include <cstdint>
#include <array>
namespace met=neptun_indicator::meter_render;
namespace geom {constexpr unsigned segments=60;}
using Coord=int;
struct Rect {Coord x,y,w,h;int left()const{return x;}int top()const{return y;}int width()const{return w;}int height()const{return h;}};
struct Point{Coord x,y;};
struct Color{unsigned rgb;static constexpr Color RGB(unsigned c){return{c};}static constexpr Color black(){return{0};}static constexpr Color red(){return{0xff0000};}static constexpr Color green(){return{0x00ff00};}static constexpr Color yellow(){return{0xffff00};}static constexpr Color grey(){return{0x808080};}static constexpr Color dark_grey(){return{0x404040};}};
namespace font{constexpr int fixed_5x8=1;}
struct Style{int font;Color bg,fg;};
struct Parent{bool is_dirty{};bool dirty()const{return is_dirty;}};
struct Painter{
    uint64_t fills{},strings{};
    static void word(uint32_t x){for(unsigned i=0;i<4;++i)std::putchar(int(uint8_t(x>>(8*i))));}
    void fill_rectangle(Rect r,Color c){++fills;word(1);word(r.x);word(r.y);word(r.w);word(r.h);word(c.rgb);}
    void draw_string(Point p,Style s,std::string_view v){++strings;word(2);word(p.x);word(p.y);word(s.font);word(s.bg.rgb);word(s.fg.rgb);word(v.size());for(unsigned char ch:v)std::putchar(ch);}
};
struct Meter {
    met::Frame desired_{},painted_{};
    bool paint_valid_{};
    Rect area{0,0,240,30};Parent* root{};
    Rect screen_rect()const{return area;}
    Parent* parent()const{return root;}
    void paint(Painter&);
};
#include "extracted_native_paint.inc"
static uint32_t rnd(){static uint32_t s=20261225u;s^=s<<13;s^=s>>17;s^=s<<5;return s;}
static met::Frame sample(unsigned i){
    met::Frame f{};
    f.available=(i%13)!=0; f.rails=(i%31)==0?uint16_t(1+rnd()%65535):0; if(f.rails)f.available=false;
    f.count[0]=f.available?uint8_t(rnd()%61):0;f.count[1]=f.available?uint8_t(rnd()%61):0;
    f.peaks=uint16_t(rnd());f.guard=uint8_t(rnd());f.db[0]=int16_t(rnd());f.db[1]=int16_t(rnd());return f;
}
int main(){
    std::array<Meter,6> meters;Parent p{};Painter painter;
    for(unsigned i=0;i<6;++i){meters[i].root=&p;meters[i].area.y=int(i*44+30);}
    for(unsigned i=0;i<3000;++i){
        // Fixed one-to-six slots; static state, text-only, full, count+peak,
        // invalid geometry, invalidating parent, unavailable and malformed
        // peak/marker values. The painter sees only deterministic mock data.
        p.is_dirty=(i%97)==0;
        for(unsigned j=0;j<6;++j){
            auto& m=meters[j];
            auto f=m.desired_;
            if(i%7==0)f=sample(i+j);
            else if(i%7==1){f.available=true;f.rails=0;f.guard=30;f.count[0]=10;f.count[1]=20;f.peaks=uint16_t(15|(25<<8));f.db[0]=-300;f.db[1]=-200;}
            else if(i%7==2){++f.count[0];++f.count[1];f.peaks=uint16_t(f.peaks+0x101);++f.db[0];++f.db[1];}
            else if(i%7==3){++f.db[0];++f.db[1];}
            else if(i%7==4){f.peaks=uint16_t(f.peaks+0x101);}
            else if(i%7==5){f.guard=55;}
            m.desired_=f;
            m.area.w=(i%211)==0?239:240;
            if(i%263==0)m.paint_valid_=false;
            Painter::word(0);Painter::word(i);Painter::word(j);
            m.paint(painter);
        }
    }
    std::fprintf(stderr,"MOCK_NATIVE_PAINT_CALLS 18000 fills=%llu strings=%llu\n",(unsigned long long)painter.fills,(unsigned long long)painter.strings);
}
