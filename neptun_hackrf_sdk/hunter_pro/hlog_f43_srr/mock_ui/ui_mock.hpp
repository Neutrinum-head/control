#pragma once
// Minimal HOST-only event/render contract adapter; not the Mayhem SDK or ABI.
#include <cstdint>
#include <string>
#include <string_view>
#include <functional>
#include <memory>
#include <vector>
#include <cassert>
#include <cstdlib>
namespace ui {
using Coord=int16_t;
struct Color{uint16_t v;static constexpr Color black(){return {0};}static constexpr Color white(){return {0xffff};}static constexpr Color cyan(){return {0x07ff};}static constexpr Color dark_cyan(){return {0x05ef};}static constexpr Color dark_blue(){return {0x17};}static constexpr Color red(){return {0xf800};}static constexpr Color green(){return {0x07e0};}static constexpr Color yellow(){return {0xffe0};}};
struct Point{Coord a,b;Coord x()const{return a;}Coord y()const{return b;}};
struct Rect{Coord x,y,w,h;Coord left()const{return x;}Coord top()const{return y;}};
struct Font{};struct Style{Font font;};
enum class KeyEvent:uint8_t{Right,Left,Down,Up,Select,Dfu,Back};using EncoderEvent=int32_t;
struct TouchEvent{enum class Type:uint32_t{Start,Move,End};Point point;Type type;};
struct Painter{
    struct Text{Point p;std::string s;uint16_t fg,bg;};std::vector<Text> drawn;unsigned fills=0,area=0;
#ifdef HLOG_SRR_RASTER
    std::vector<uint32_t> raster=std::vector<uint32_t>(240u*280u,0);
    unsigned pixels=0;
#endif
#ifdef HLOG_RR_TRACE
    std::vector<std::string> trace;
#endif
    void fill_rectangle(Rect r,Color c){assert(r.x>=0&&r.y>=0&&r.w>=0&&r.h>=0&&r.x+r.w<=240&&r.y+r.h<=280);++fills;area+=unsigned(r.w)*unsigned(r.h);
#ifdef HLOG_SRR_RASTER
        pixels+=unsigned(r.w)*unsigned(r.h);for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x)raster[y*240+x]=c.v;
#endif
#ifdef HLOG_RR_TRACE
        trace.push_back("R:"+std::to_string(r.x)+":"+std::to_string(r.y)+":"+std::to_string(r.w)+":"+std::to_string(r.h)+":"+std::to_string(c.v));
#else
        (void)c;
#endif
    }
    int draw_string(Point p,const Font&,Color fg,Color bg,std::string_view s){assert(p.x()>=0&&p.y()>=0&&p.y()+16<=280&&size_t(p.x())+s.size()*8<=240);drawn.push_back({p,std::string(s),fg.v,bg.v});
#ifdef HLOG_SRR_RASTER
        pixels+=unsigned(s.size())*128u;for(unsigned j=0;j<s.size();++j)for(unsigned y=0;y<16;++y)for(unsigned x=0;x<8;++x){const unsigned c=static_cast<unsigned char>(s[j]);const bool on=c!=' '&&((c>>((x+y)%8))&1u);raster[(p.y()+y)*240+p.x()+j*8+x]=on?fg.v:bg.v;}
#endif
#ifdef HLOG_RR_TRACE
        trace.push_back("T:"+std::to_string(p.x())+":"+std::to_string(p.y())+":"+std::to_string(fg.v)+":"+std::to_string(bg.v)+":"+std::string(s));
#endif
        return int(s.size()*8);
    }
    bool has(const char* s)const{for(const auto& t:drawn)if(t.s.find(s)!=std::string::npos)return true;return false;}
};
class Widget{public:Widget()=default;explicit Widget(Rect r):r_(r){}virtual ~Widget()=default;virtual void paint(Painter&)=0;virtual bool on_key(KeyEvent){return false;}virtual bool on_encoder(EncoderEvent){return false;}virtual bool on_touch(TouchEvent){return false;}virtual void on_focus(){}virtual void focus(){on_focus();}void set_focusable(bool){}void set_dirty(){}Rect screen_rect()const{return r_;}const Style& style()const{static Style s;return s;}private:Rect r_{0,0,240,280};};
class View:public Widget{public:void paint(Painter&)override{}virtual std::string title()const{return "";}void add_children(std::initializer_list<Widget*> a){children_.insert(children_.end(),a.begin(),a.end());}const std::vector<Widget*>& children()const{return children_;}private:std::vector<Widget*> children_;};
class NavigationView{public:std::unique_ptr<View> view;bool popped=false;std::string modal;std::function<void(std::string&)> done;std::string* editing=nullptr;uint8_t keyboard_mode=0;View* push_view(std::unique_ptr<View> v){view=std::move(v);return view.get();}void pop(){popped=true;}void display_modal(const std::string&,const std::string& s){modal=s;}};
class AlphanumView:public View{};
inline void text_prompt(NavigationView& nav,std::string& value,size_t,uint8_t mode,std::function<void(std::string&)> done){nav.keyboard_mode=mode;nav.editing=&value;nav.done=std::move(done);}
}
#define ENTER_KEYBOARD_MODE_ALPHA 0
#define ENTER_KEYBOARD_MODE_DIGITS 1
struct application_information_t{uint8_t* p;void(*entry)(ui::NavigationView&);uint32_t header,version;char name[16];uint8_t icon[32];uint16_t color;enum class Dummy:uint8_t{};int location;int position;char tag[4];uint32_t offset;};
namespace app_location_t {constexpr int UTILITIES=1;}
#define CURRENT_HEADER_VERSION 3
#define VERSION_MD5 0xf30eccf7
inline void chHeapStatus(void*,size_t* p){*p=32768;}inline size_t chCoreStatus(){return 0;}inline void* chHeapAlloc(void*,size_t n){return std::malloc(n);}inline void chHeapFree(void* p){std::free(p);}
