// SPDX-License-Identifier: GPL-2.0-or-later
// Host-only mock: actual extracted UI entry bodies; no acquisition or hardware.
#include "meter_render.hpp"
#include "widget_layout.hpp"
#include "indicator_dark_ink.hpp"
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
#include <initializer_list>
namespace met=neptun_indicator::meter_render;
namespace pv=neptun_indicator::presentation;
namespace geom=neptun_indicator::layout;
namespace wl=neptun_indicator::widget_layout;
namespace pal=neptun::ui_common::dark;
using Coord=int;
struct Rect{int x,y,w,h;int left()const{return x;}int top()const{return y;}int width()const{return w;}int height()const{return h;}};
struct Point{Coord x,y;};
struct Color{
    uint16_t v;
    static constexpr Color RGB(uint32_t n){return {neptun::ui_common::rgb565(n)};}
    static constexpr Color black(){return RGB(0);}
    static constexpr Color green(){return RGB(0x00ff00);}
    static constexpr Color yellow(){return RGB(0xffff00);}
    static constexpr Color red(){return RGB(0xff0000);}
    static constexpr Color grey(){return RGB(0x808080);}
    static constexpr Color dark_grey(){return RGB(0x404040);}
};
namespace font{constexpr int fixed_5x8=1;}
struct Style{int f;Color background,foreground;};
struct Fill{Rect rect;Color color;};
struct Glyph{Point point;Style style;std::string text;};
struct Painter{
    std::vector<Fill> fills;
    std::vector<Glyph> glyphs;
    void fill_rectangle(Rect r,Color c){fills.push_back({r,c});}
    void draw_string(Point p,Style s,std::string_view text){glyphs.push_back({p,s,std::string(text)});}
    void reset(){fills.clear();glyphs.clear();}
};
struct LocalButton{
    enum Tint:uint8_t { Default,Cyan,Yellow,Green,Red,Gray };
    int id{};
    bool focused{},armed_{},enabled_{true},label_only_{};
    char label_[48]{};
    Tint tint_{};
    uint8_t length_{};
    unsigned dirties{};
    Rect area{0,0,75,14};
    Style base{font::fixed_5x8,Color{pal::background},Color{pal::primary}};
    bool has_focus()const{return focused;}
    const Style& style()const{return base;}
    Rect screen_rect()const{return area;}
    void set_dirty(){++dirties;}
    void set_focusable(bool enabled){enabled_=enabled;if(!enabled)armed_=false;}
    void set(std::string_view s){set_text(s);}
    void set_text(const char*);
    void set_text(std::string_view);
    void set_tinted_text(const char*,Tint);
    void paint(Painter&);
    std::string_view caption()const{return {label_,length_};}
};
#include "g05_button.inc"
struct Parent{bool dirty()const{return false;}};
struct Meter{
    met::Frame desired_{},painted_{};
    bool paint_valid_{};
    // G08 adds a reference method inside the existing extracted meter span.
    // Retain all original rendering assertions and mock its new local fields.
    uint8_t reference_[2]{255,0};
    unsigned dirties{};
    void set_dirty(){++dirties;}
    void reference(bool,bool);
    unsigned resets{};
    Rect screen_rect()const{return {0,0,240,30};}
    Parent* parent()const{return nullptr;}
    void paint(Painter&);
    void present(int){++resets;}
};
#include "g05_meter.inc"
static int empty_record(){return 0;}
struct NativeView{
    struct Row{
        LocalButton name,audio,enable,frequency;
        Meter meter{};
        bool initialized{};
        void set_initialized(bool);
    };
    Row rows_[geom::visible_rows];
    LocalButton profile_,footer_[3];
    bool running_{};
    uint8_t bank_{};
    LocalButton& run_button(){return footer_[0];}
    void present_metadata(unsigned,std::string_view,std::string_view,bool,bool,bool=false,uint8_t=0,bool=true);
    void clear(unsigned);
    void set_profile(std::string_view,bool,unsigned=10);
};
#include "g05_label.inc"
#include "g05_prefix.inc"
#include "g05_profile.inc"
#include "g05_metadata.inc"
static std::string right(std::string_view s){
    const auto end=s.find_last_not_of(' ');
    const auto n=end==std::string_view::npos?0:end+1;
    return std::string(7-n,' ')+std::string(s.substr(0,n));
}
static void texts(){
    uint64_t checks=0;
    for(unsigned v=0;v<=65535;++v){
        const auto code=int16_t(v<32768?v:int(v)-65536);
        for(unsigned j=0;j<2;++j)for(bool avail:{false,true}){
            met::Frame f{};f.available=avail;f.db[j]=code;
            for(unsigned rails:{0u,v}){
                f.rails=uint16_t(rails);
                char old[8],now[8];met::text(f,j,old);met::text<true,true>(f,j,now);
                assert(now[7]==0);
                std::string expected;
                if(!rails&&avail&&neptun_indicator::presentation::finite(code)){
                    const int n=code,rounded=n<0?-((-n+5)/10):(n+5)/10;
                    expected=std::to_string(rounded);expected=std::string(7-expected.size(),' ')+expected;
                }else expected=right(std::string_view(old,7));
                assert(std::string_view(now,7)==expected&&std::strchr(now,'.')==nullptr);
                ++checks;
            }
        }
    }
    std::printf("G07_INTEGER_ALIGNMENT_PASS %llu strings\n",(unsigned long long)checks);
}
static void pixel_and_text(){
    Meter m{};Painter p;auto& f=m.desired_;
    f.available=true;f.count[0]=9;f.count[1]=11;f.peaks=uint16_t(37|(24<<8));f.guard=17;
    f.db[0]=-423;f.db[1]=19;m.paint(p);
    assert(p.fills.size()==121&&p.glyphs.size()==2);
    for(unsigned j=0;j<2;++j)for(unsigned k=0;k<60;++k){
        const auto& paint=p.fills[1+j*60+k];
        assert(paint.rect.x==int(4+3*k)&&paint.rect.y==int(3+13*j)&&paint.rect.w==2&&paint.rect.h==10);
        assert(paint.color.v==meter_colors[j][met::pixel(f,j,k)].v);
    }
    assert(p.glyphs[0].text=="    -42"&&p.glyphs[1].text=="      2");
    p.reset();f.db[0]=100;f.db[1]=-1000;m.paint(p);
    assert(p.fills.empty()&&p.glyphs.size()==2);
    assert(p.glyphs[0].text=="     10"&&p.glyphs[1].text=="   -100");
    const auto before=f;
    p.reset();++f.count[0];f.peaks=uint16_t(f.peaks-1);m.paint(p);
    size_t draws=0;
    for(unsigned j=0;j<2;++j)for(unsigned k=0;k<60;++k)if(met::pixel(f,j,k)!=met::pixel(before,j,k)){
        const auto& q=p.fills.at(draws++);
        assert(q.rect.x==int(4+3*k)&&q.rect.y==int(3+13*j)&&q.color.v==meter_colors[j][met::pixel(f,j,k)].v);
    }
    assert(p.fills.size()==draws&&p.glyphs.empty());
    std::puts("G07_ACTUAL_METER_PAINT_PASS marker/fill unchanged; exact aligned text");
}
static void shade(LocalButton& b,std::string_view expected,uint16_t fg,uint16_t bg){
    Painter p;b.paint(p);
    assert(p.fills.size()==1&&p.glyphs.size()==1);
    assert(p.fills[0].color.v==bg&&p.glyphs[0].style.background.v==bg&&p.glyphs[0].style.foreground.v==fg);
    assert(p.glyphs[0].text==expected);
}
static void metadata(){
    NativeView v;unsigned checks=0;
    const std::string_view range="1234567890-2345678901";
    assert(range.size()==21);
    for(unsigned i=0;i<geom::visible_rows;++i){
        auto& r=v.rows_[i];r.name.area={0,0,int(wl::channel_name(i).w),14};r.frequency.area={0,0,int(wl::channel_range(i).w),14};
        r.audio.area={0,0,int(wl::channel_audio(i).w),14};r.enable.area={0,0,int(wl::channel_enable(i).w),14};
        r.frequency.label_only_=true;r.frequency.enabled_=false;
        v.clear(i);assert(!r.initialized&&r.meter.resets==1);
        shade(r.name,"---",pal::accent,pal::background);shade(r.audio,"---",pal::muted,pal::background);
        shade(r.enable,"OFF",pal::danger,pal::background);
        for(unsigned flags=0;flags<16;++flags){
            bool enabled=flags&1,audio=flags&2,automatic=flags&4;uint8_t guard=flags&8?1:0;
            v.present_metadata(i,"CHANNEL LONG LABEL",range,enabled,audio,automatic,guard);
            assert(r.initialized);
            shade(r.name,"CHANNEL LONG...",pal::accent,pal::panel);
            shade(r.frequency,range,pal::primary,pal::background);
            shade(r.enable,enabled?(automatic?"AR":"ON"):"OFF",enabled?pal::success:pal::danger,pal::panel);
            shade(r.audio,audio?(guard?"ALM":"SND"):"MUT",audio?pal::success:pal::muted,pal::panel);
            r.enable.focused=true;
            shade(r.enable,enabled?(automatic?"AR":"ON"):"OFF",enabled?pal::success:pal::danger,pal::selection);
            r.enable.focused=false;++checks;
        }
        v.clear(i);assert(!r.initialized&&r.meter.resets==2&&r.frequency.caption().empty());
    }
    LocalButton b;b.area={0,0,78,22};b.set_tinted_text("STOP",LocalButton::Yellow);
    shade(b,"STOP",pal::time,pal::panel);
    b.focused=true;shade(b,"STOP",pal::time,pal::selection);b.focused=false;
    const unsigned dirty=b.dirties;b.set_tinted_text("STOP",LocalButton::Yellow);assert(b.dirties==dirty);
    b.set_tinted_text("STOP",LocalButton::Red);assert(b.dirties>dirty&&b.caption()=="STOP");
    shade(b,"STOP",pal::danger,pal::panel);
    v.footer_[0].set_tinted_text("START",LocalButton::Yellow);v.footer_[0].area={0,0,78,22};
    v.profile_.area={0,0,240,16};v.set_profile("Test",true,8);
    assert(v.profile_.caption()=="P09 Test");shade(v.footer_[0],"STOP",pal::time,pal::panel);
    v.set_profile("Test",false,8);shade(v.footer_[0],"START",pal::time,pal::panel);
    assert(wl::header_fits());std::printf("G07_ACTUAL_METADATA_COLOR_PASS %u states; dark backgrounds, full 21-glyph range\n",checks);
}
int main(){texts();pixel_and_text();metadata();}
