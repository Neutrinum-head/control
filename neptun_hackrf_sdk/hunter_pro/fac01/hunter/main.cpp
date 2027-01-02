// SPDX-License-Identifier: GPL-2.0-or-later
// HP06 laboratory RX candidate. No TX operations.
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_painter.hpp"
#include "ui_navigation.hpp"
#include "ui_receiver.hpp"
#include "external_app.hpp"
#include "event_m0.hpp"
#include "portapack.hpp"
#include "radio.hpp"
#include "portapack_persistent_memory.hpp"
#include "hunter_pro_p03_m0.hpp"
#include "history.hpp"
#include "storage.hpp"
#include "archive_owner.hpp"
#include "audio.hpp"
#include "rx_plan.hpp"
#include "audio_gate.hpp"
#include <cstring>
#include <new>
#include <utility>
namespace ui::external_app::neptun_ui_lab {
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char dsp_labels[]="SWT ms\0DSP cycles last\0DSP cycles max\0Event latency max ms\0RX guard drops\0Drop busy\0Cancelled captures\0Event losses";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char loss_labels[]="Detector omitted\0FIFO losses\0Store omitted\0Pause last ms\0Tune last ms\0Bind last ms\0DSP frames\0IQ captured";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char heap_labels[]="Heap free bytes\0Core free bytes\0Total free bytes\0Heap fragments\0View bytes\0Arena bytes\0Min reserve bytes\0Largest block";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char setup_labels[]="START MHz\0END MHz\0STEP MHz\0THR +dB\0LNA dB\0VGA dB\0RF AMP 0/1\0EXT ATT dB\0MERGE kHz\0BASELINE";
namespace hp=hunter_pro::p02;
namespace hm=hunter_pro::p03;
namespace fr=hunter_f6;
#define HUNTER_APP_NAME "n-HUNTER FAC-02"
// Construct each initially empty callback directly; do not instantiate the
// libstdc++ assignment/swap path in the external app translation unit.
template<class F> static void bind_button(Button& button,F&& fn){
    using Action=std::function<void(Button&)>;
    button.on_select.~Action();
    new (static_cast<void*>(&button.on_select)) Action(std::forward<F>(fn));
}
// A single ownership transfer implementation for both views. No raw SDK push
// overload (declared but not defined at this pin), and no duplicate push<T> paths.
__attribute__((noinline,noipa)) static View* push_owned(NavigationView& nav,View* view){
    return nav.push_view(std::unique_ptr<View>(view));
}
static void digits(char* p,unsigned n,uint32_t v){for(unsigned i=n;i;){p[--i]=char('0'+v%10);v/=10;}}
static void decimal(char* p,uint32_t v){char tmp[10];unsigned n=0;do{tmp[n++]=char('0'+v%10);v/=10;}while(v);for(unsigned i=0;i<n;++i)p[i]=tmp[n-1-i];p[n]=0;}
static void freq(char* p,uint32_t khz){digits(p,4,khz/1000);p[4]='.';digits(p+5,3,khz%1000);p[8]=0;}
static void count6(char* p,uint32_t n){if(n>999999u){std::memcpy(p,">999k ",6);return;}digits(p,6,n);}
class TextLine final:public Widget{
public:
    explicit TextLine(Rect r):Widget(r){}
    void set(const char* s,Color c=Color::white()){
        if(std::strcmp(text_,s)==0&&color_.v==c.v)return;
        unsigned i=0;for(;i<29&&s[i];++i)text_[i]=s[i];text_[i]=0;color_=c;set_dirty();
    }
    void paint(Painter& p)override{auto r=screen_rect();p.fill_rectangle(r,Color::black());p.draw_string(Point{r.left(),r.top()},style().font,color_,Color::black(),text_);}
private:char text_[30]{};Color color_=Color::white();
};
struct DiagData{char line[8][30]{};uint8_t stop_reason=0;};
class Board final:public Widget{
public:
    Board(const hm::TopSessionStore& m,hm::Selection& s,const hm::Editor& e,const hm::ManualFilters& manual,const bool& diag,const uint8_t& detail,const DiagData& d,hm::IgnoreList& ig,bool& page,bool& log,bool& dirty,const uint32_t& epoch)
        :Widget({4,34,232,222}),m_(m),selection_(s),editor_(e),manual_(manual),diag_(diag),detail_(detail),d_(d),ignores_(ig),ignore_page_(page),log_page_(log),state_dirty_(dirty),epoch_(epoch){set_focusable(true);}
    void invalidate(){fresh_=true;set_dirty();}
    void on_focus()override{set_dirty();}
    void on_blur()override{set_dirty();}
    bool on_encoder(EncoderEvent e)override{if(diag_)return false;selection_.move(int(e),count());set_dirty();return true;}
    bool on_key(KeyEvent e)override{
        if(diag_)return false;
        if(e==KeyEvent::Up||e==KeyEvent::Down){const auto n=count();if(!n||(e==KeyEvent::Up&&selection_.selected==0)||(e==KeyEvent::Down&&selection_.selected+1>=n))return false;selection_.move(e==KeyEvent::Up?-1:1,n);set_dirty();return true;}
        if(e==KeyEvent::Select){toggle();return true;}return false;
    }
    bool on_touch(TouchEvent e)override{
        if(diag_||e.type!=TouchEvent::Type::Start)return false;
        const int y=e.point.y()-screen_rect().top();if(y<112||y>=208)return false;
        unsigned i=first()+unsigned(y-112)/16;if(i>=count())return false;selection_.selected=i;focus();set_dirty();return true;
    }
    fac::Edit change{};
    bool collecting=false;
    void toggle(){
        const auto i=selection_.selected;if(i>=count())return;
        if(collecting){
            if(ignore_page_){
                const auto& v=ignores_.rows[i];
                change.request(v.khz,v.tolerance,true);
            }else change.request(m_.rows[index(i)].frequency(),editor_.active.merge,false);
            set_dirty();return;
        }
        const bool ok=ignore_page_?ignores_.erase(i):ignores_.toggle(m_.rows[index(i)].frequency(),editor_.active.merge);
        if(ok){state_dirty_=true;selection_.move(0,count());set_dirty();}
    }
    void paint(Painter& p)override{
        auto r=screen_rect();const int x=r.left(),y=r.top();const auto bg=Color::black();const auto& f=style().font;
        if(f.char_width()>8||f.line_height()>16)return;
        auto text=[&](int a,int b,const char* s,Color c){p.draw_string(Point{x+a,y+b},f,c,bg,s);};
        if(diag_){p.fill_rectangle(r,bg);char reason[]="DIAG 2 / STOP CODE 00";digits(reason+sizeof(reason)-3,2,d_.stop_reason);text(0,0,detail_==2?"DIAG 3 / MEMORY":detail_?(d_.stop_reason?reason:"DIAG 2 / LOSSES"):"DIAG 1 / RF AUDIT",Color::cyan());for(unsigned i=0;i<8;++i)text(0,20+int(i)*22,d_.line[i],Color::white());fresh_=true;return;}
        const auto& s=editor_.active;
        if(fresh_){p.fill_rectangle(r,bg);p.draw_rectangle(Rect{x,y,232,64},Color::grey());char a[9],b[9];freq(a,s.start);freq(b,s.end);text(0,64,a,Color::cyan());text(160,64,b,Color::cyan());}
        const unsigned visible_count=count();selection_.move(0,visible_count);
        const uint8_t thr=height(int(s.threshold)*100);
        for(auto& column:next_)column={};
        const bool repaint_all=fresh_||thr!=drawn_threshold_;
        auto marker=[&](uint32_t khz,int excess,uint8_t kind){
            if(khz<s.start||khz>s.end)return;
            const unsigned j=hm::board_column(khz,s.start,s.end);
            const uint8_t v=height(excess);if(kind>next_[j].kind||(kind==next_[j].kind&&v>next_[j].height)){next_[j].kind=kind;next_[j].height=v;}
        };
        const unsigned chosen=!ignore_page_&&has_focus()&&selection_.selected<visible_count?index(selection_.selected):m_.count;
        for(unsigned k=0;k<m_.count;++k){const auto& row=m_.rows[k];if(!row.visible(s.threshold,epoch_))continue;
            const uint8_t kind=k==chosen?5:ignores_.find(row.frequency())>=0?3:row.presence()==hm::Presence::present?4:row.presence()==hm::Presence::absent?2:1;
            marker(row.frequency(),int(row.excess10())*10,kind);}
        if(ignore_page_&&selection_.selected<ignores_.count){
            const auto k=ignores_.rows[selection_.selected].khz;int excess=1200;
            for(unsigned i=0;i<m_.count;++i)if(ignores_.find(m_.rows[i].frequency())==int(selection_.selected)){
                const int v=int(m_.rows[i].excess10())*10;if(v>excess)excess=v;}
            marker(k,excess,5);
        }
        for(unsigned j=0;j<hm::Trace::width;++j){
            auto a=next_[j];auto& b=drawn_[j];if(!hm::board_column_changed(a,b,repaint_all))continue;
            const int xx=x+1+int(j);p.draw_vline(Point{xx,y+1},62,bg);p.draw_vline(Point{xx,y+61},2,Color::grey());
            if(thr&&(j&3u)<2u)p.draw_vline(Point{xx,y+61-thr},2,Color::yellow());
            if(a.kind){
                const auto c=a.kind==5?Color::red():a.kind==2?Color::orange():a.kind==4?Color::green():a.kind==3?Color::grey():Color::cyan();
                if(a.kind<=2){for(int z=0;z<a.height;z+=5)p.draw_vline(Point{xx,y+61-a.height+z},a.height-z<2?a.height-z:2,c);}
                else p.draw_vline(Point{xx,y+61-a.height},a.height,c);
            }
            b=a;
        }
        drawn_threshold_=thr;
        char title[]="LIVE TOP-20 000";
        if(ignore_page_)std::memcpy(title,"IGNORE LIST",11);
        else if(log_page_)std::memcpy(title,"CACHE   LOG",11);
        digits(title+12,3,visible_count);
        const auto banner=ignore_page_?Color::dark_orange():Color::dark_cyan();
        p.fill_rectangle(Rect{x,y+80,232,16},banner);p.draw_string(Point{x+4,y+80},f,Color::white(),banner,title);
        text(0,96,ignore_page_?"MHz           +/- kHz":"#   MHz     LVdB SPANs BW(M)",Color::cyan());
        for(unsigned i=0;i<6;++i){
            unsigned k=first()+i;char line[29];std::memset(line,' ',28);line[28]=0;uint8_t kind=0;
            if(k<visible_count){
                if(ignore_page_){digits(line,3,k+1);freq(line+4,ignores_.rows[k].khz);line[12]=' ';digits(line+17,5,ignores_.rows[k].tolerance);kind=1;}
                else{const unsigned j=index(k);const auto& row=m_.rows[j];format(line,j,row.snapshot());kind=ignores_.find(row.frequency())>=0?1:row.presence()==hm::Presence::present?2:row.presence()==hm::Presence::absent?4:5;}
                if(k==selection_.selected&&has_focus())kind|=8u;
            }else if(i==0&&!visible_count){std::memcpy(line,ignore_page_?"LIST EMPTY":"NO EVENTS",ignore_page_?10:9);kind=5;}
            if(fresh_||row_kind_[i]!=kind||std::memcmp(row_text_[i],line,29)){
                row_kind_[i]=kind;std::memcpy(row_text_[i],line,29);
                const auto fill=(kind&8u)?Color::dark_blue():bg;
                const auto text_kind=kind&7u;
                p.fill_rectangle(Rect{x,y+112+int(i*16),232,16},fill);
                p.draw_string(Point{x,y+112+int(i*16)},f,text_kind==4?Color::orange():text_kind==1?Color::grey():text_kind==5?Color::cyan():Color::white(),fill,line);
            }
        }
        fresh_=false;
    }
    unsigned count()const{if(ignore_page_)return ignores_.count;return m_.display_index(UINT32_MAX,log_page_,editor_.active.threshold,epoch_);}
private:
    unsigned index(unsigned ordinal)const{return m_.display_index(ordinal,log_page_,editor_.active.threshold,epoch_);}
    static uint8_t height(int cdb){return uint8_t(cdb<=0?1:cdb>=8000?60:1+cdb*59/8000);}
    unsigned first()const{return selection_.selected>=6?selection_.selected-5:0;}
    static void format(char* out,unsigned k,const hp::Record& e){
        digits(out,3,k+1);const uint32_t f=(e.khz+5)/10;digits(out+4,4,f/100);out[8]='.';digits(out+9,2,f%100);
        const uint32_t db=uint32_t(e.db10<0?-e.db10:e.db10);const uint32_t rounded=(db+5)/10;
        out[12]=e.db10<0&&rounded?'-':'+';digits(out+13,3,rounded);
        const uint32_t seconds=uint32_t(e.last_tick_ms-e.tick_ms)/1000;
        if(seconds<=99999u)digits(out+17,5,seconds);else std::memcpy(out+17,">99k ",5);
        if(e.width_khz){const uint32_t w=(e.width_khz+5)/10;digits(out+23,2,w/100);out[25]='.';digits(out+26,2,w%100);}
        else std::memcpy(out+23,"-----",5);
    }
    const hm::TopSessionStore& m_;hm::Selection& selection_;const hm::Editor& editor_;const hm::ManualFilters& manual_;const bool& diag_;const uint8_t& detail_;const DiagData& d_;
    hm::IgnoreList& ignores_;bool& ignore_page_;bool& log_page_;bool& state_dirty_;const uint32_t& epoch_;bool fresh_=true;
    hm::BoardColumn drawn_[hm::board_width]{},next_[hm::board_width]{};char row_text_[6][29]{};uint8_t row_kind_[6]{},drawn_threshold_=0;
};
class QuickPanel final:public Widget{
public:
    QuickPanel(hm::Editor& e,bool& request,bool& dirty,bool& redraw):Widget({4,16,232,16}),e_(e),request_(request),dirty_(dirty),redraw_(redraw){set_focusable(true);}
    bool on_key(KeyEvent k)override{if(k==KeyEvent::Left&&field_){--field_;set_dirty();return true;}if(k==KeyEvent::Right&&field_<2){++field_;set_dirty();return true;}return false;}
    bool on_touch(TouchEvent t)override{if(t.type!=TouchEvent::Type::Start)return false;int x=t.point.x()-screen_rect().left();if(x<0||x>=232)return false;field_=unsigned(x)/78;focus();set_dirty();return true;}
    bool on_encoder(EncoderEvent v)override{
        if(hm::adjust_field(e_.active,field_==2?3:4+field_,int(v))){request_=true;dirty_=true;redraw_=true;set_dirty();}return true;
    }
    void paint(Painter& p)override{
        const auto r=screen_rect();const auto& f=style().font;const auto& s=e_.active;
        for(unsigned i=0;i<3;++i){char t[]="LNA 00";if(i==1)std::memcpy(t,"VGA",3);if(i==2)std::memcpy(t,"THR",3);
            digits(t+4,2,i==0?s.lna:i==1?s.vga:s.threshold);
            const auto bg=has_focus()&&i==field_?Color::dark_cyan():Color::black();
            const int x=r.left()+int(i)*78;p.fill_rectangle(Rect{x,r.top(),76,16},bg);
            p.draw_string(Point{x,r.top()},f,request_?Color::yellow():Color::white(),bg,t);}
    }
private:hm::Editor& e_;bool& request_;bool& dirty_;bool& redraw_;unsigned field_=0;
};
class SetupPanel final:public Widget{
public:
    SetupPanel(NavigationView& nav,hm::Editor& e,hm::ManualFilters& manual,neptun_notification::Mode& sound):Widget({4,8,232,234}),nav_(nav),e_(e),manual_(manual),sound_(sound){set_focusable(true);}
    void begin_edit(){manual_page_=false;mf_=0;touch_=false;}
    bool on_encoder(EncoderEvent v)override{
        if(!manual_page_&&e_.field==14)adjust_sound(int(v));
        else if(!manual_page_)e_.adjust(int(v));
        else if(mf_%3==0&&int(v)){const uint32_t bit=1u<<(mf_/3);if(int(v)>0)manual_.enabled|=bit;else manual_.enabled&=~bit;}
        else if(mf_%3&&int(v)){auto& r=manual_.user[mf_/3];auto& k=mf_%3==1?r.lo:r.hi;k=hm::Editor::clamp(int64_t(k)+int64_t(int(v))*e_.draft.step,10000,7100000);}
        set_dirty();return true;
    }
    bool on_key(KeyEvent v)override{
        if(v==KeyEvent::Up||v==KeyEvent::Down){
            if(manual_page_){if(v==KeyEvent::Up&&mf_==0){manual_page_=false;e_.field=14;}else if(v==KeyEvent::Down&&mf_==8)return false;else mf_=unsigned(int(mf_)+(v==KeyEvent::Up?-1:1));}
            else if(v==KeyEvent::Down&&e_.field==13)e_.field=14;
            else if(v==KeyEvent::Down&&e_.field==14){manual_page_=true;mf_=0;}
            else if(v==KeyEvent::Up&&e_.field==14)e_.field=13;
            else{if(v==KeyEvent::Up&&e_.field==0)return false;e_.select(v==KeyEvent::Up?-1:1);}
            set_dirty();return true;
        }
        if(v==KeyEvent::Select&&(manual_page_||e_.field<3||e_.field>=10)){activate();return true;}return false;
    }
    bool on_touch(TouchEvent v)override{
        if(v.type==TouchEvent::Type::Start){
            int y=v.point.y()-screen_rect().top();if(y<0||y>=234)return false;
            if(y>=218){if(manual_page_){manual_page_=false;e_.field=0;}else if(e_.field>=10){manual_page_=true;mf_=0;}else e_.field=10;touch_=false;focus();set_dirty();return true;}
            if(manual_page_){if(y>=180)return false;mf_=unsigned(y)/20;}
            else if(e_.field>=10){if(y>=100)return false;e_.field=10+unsigned(y)/20;}
            else{if(y>=200)return false;e_.field=unsigned(y)/20;}
            touch_=true;focus();set_dirty();return true;
        }
        if(v.type==TouchEvent::Type::End&&touch_){touch_=false;activate();return true;}return true;
    }
    void paint(Painter& p)override{
        auto r=screen_rect();const int x=r.left(),y=r.top();const auto bg=Color::black();p.fill_rectangle(r,bg);const auto& f=style().font;
        auto row=[&](unsigned i,const char* label,uint32_t value,bool isfreq,bool manual=false){
            int yy=y+int(manual?i:i>=10?i-10:i)*20;auto fill=(manual?mf_:e_.field)==i?Color::dark_cyan():bg;p.fill_rectangle(Rect{x,yy,232,19},fill);
            p.draw_string(Point{x,yy},f,Color::white(),fill,label);char v[12];if(!manual&&i==14){const char* mode=value==1?"BEEP":value==2?"2-TONE":"OFF";std::memcpy(v,mode,std::strlen(mode)+1);}else if(manual?i%3==0:i>=9)std::memcpy(v,value?"ON":"OFF",value?3:4);else if(isfreq)freq(v,value);else decimal(v,value);
            p.draw_string(Point{x+136,yy},f,Color::yellow(),fill,v);
        };
        const bool filters=e_.field>=10;
        if(manual_page_){
            for(unsigned j=0;j<9;++j){const unsigned group=j/3,field=j%3;
                char label[]="USER 1 FROM";label[5]=char('1'+group);if(field==0)label[6]=0;else if(field==2){label[7]='T';label[8]='O';label[9]=0;}
                row(j,label,field==0?manual_.enabled&(1u<<group):field==1?manual_.user[group].lo:manual_.user[group].hi,field!=0,true);
            }
            p.draw_string(Point{x,y+182},f,Color::cyan(),bg,"ON = HIDE IN LIVE");
        }else if(filters){
            row(10,"FM",e_.draft_filters&1u,false);row(11,"GSM BASE 2/3/4G",e_.draft_filters&2u,false);
            row(12,"WiFi 2.4",e_.draft_filters&4u,false);row(13,"WiFi 5.8",e_.draft_filters&8u,false);
            row(14,"SOUND",uint8_t(sound_),false);
            p.draw_string(Point{x,y+110},f,Color::cyan(),bg,"ON = HIDE IN LIVE");
            p.draw_string(Point{x,y+128},f,Color::cyan(),bg,"LOG UNCHANGED");
            p.draw_string(Point{x,y+146},f,Color::yellow(),bg,"SOUND: ALERT");
        }else{
            const char* label=setup_labels;
            for(unsigned i=0;i<10;++i){
                row(i,label,hm::field_value(e_.draft,i),i<3);
                label+=std::strlen(label)+1;
            }
        }
        const bool valid=e_.valid()&&manual_.valid()&&neptun_notification::valid(sound_);
        p.draw_string(Point{x,y+202},f,valid?Color::green():Color::red(),bg,valid?(manual_page_?"SELECT/TAP = EDIT":filters?"SELECT/TAP = TOGGLE":"SELECT/TAP = KEYPAD"):"INVALID RANGE/SETTING");
        p.draw_string(Point{x,y+218},f,Color::yellow(),bg,manual_page_?"< BACK TO SET":filters?"USER FILTERS >":"BAND FILTERS >");
    }
private:
    void activate(){
        if(manual_page_){if(mf_%3==0){manual_.enabled^=1u<<(mf_/3);set_dirty();}else keypad();}
        else if(e_.field==14){adjust_sound(1);set_dirty();}else if(e_.field<3)keypad();else if(e_.field>=10){e_.toggle_filter();set_dirty();}
    }
    void adjust_sound(int direction){if(!direction)return;const unsigned v=uint8_t(sound_);sound_=static_cast<neptun_notification::Mode>((v+(direction>0?1u:2u))%3u);}
    void keypad(){
        const unsigned field=manual_page_?14+mf_:e_.field;
        uint32_t v=0;
        if(field>=14){const unsigned i=field-14;const auto& r=manual_.user[i/3];v=i%3==1?r.lo:r.hi;}
        else{if(field>=3)return;v=field==0?e_.draft.start:field==1?e_.draft.end:e_.draft.step;}
        auto* k=static_cast<FrequencyKeypadView*>(push_owned(nav_,new FrequencyKeypadView(nav_,int64_t(v)*1000)));
        k->on_changed=[this,field](rf::Frequency value){
            if(field>=14){const unsigned i=field-14;auto& rr=manual_.user[i/3];auto& dest=i%3==1?rr.lo:rr.hi;dest=value==0?0:hm::Editor::clamp(value/1000,10000,7100000);}
            else e_.set_freq(field,value/1000);
            set_dirty();
        };
    }
    NavigationView& nav_;hm::Editor& e_;hm::ManualFilters& manual_;neptun_notification::Mode& sound_;unsigned mf_=0;bool manual_page_=false,touch_=false;
};
// Runtime-only arena is owned by the single guarded HunterView allocation.
// No additional page allocation or file-backed zero-filled workspace.
// One FP32 floor per unfiltered background window; allowed edge slices share its floor.
// The two workspaces have disjoint lifetimes: baseline only during a session,
// settings scratch only in constructor / stopped-side save. Neither stores a
// reference to the other union member across a lifetime transition.
struct ViewArena {
    struct BaselineBlock {float value[710];};
    hm::TopSessionStore store{};
    union Workspace {
        BaselineBlock baseline;
        hm::SavedStateV4 state;
        hm::ArchivePrefix prefix;
        Workspace():baseline{}{}
    } work;
    void begin_baseline(){::new(static_cast<void*>(&work.baseline)) BaselineBlock{};}
    hm::SavedStateV4& state_scratch(){return *::new(static_cast<void*>(&work.state)) hm::SavedStateV4{};}
    hm::ArchivePrefix& prefix_scratch(){return *::new(static_cast<void*>(&work.prefix)) hm::ArchivePrefix{};}
    float (&baseline())[710]{return work.baseline.value;}
};
static_assert(sizeof(hm::TopSessionStore)==732,"20-record display budget");
static_assert(sizeof(ViewArena)==3572,"exact display + baseline arena budget");

// The pinned ChibiOS API returns fragment count, not largest block.
// Snapshot only on stopped-side UI/launch paths; no heap walks in acquisition.
struct HeapSnapshot {size_t pool,core,fragments;size_t total()const{return pool+core;}};
static HeapSnapshot heap_snapshot(){size_t pool=0;const auto fragments=chHeapStatus(nullptr,&pool);return {pool,chCoreStatus(),fragments};}
static size_t available_heap(){return heap_snapshot().total();}
static void memory_report(char (&msg)[96],const char* reason,const HeapSnapshot& h,size_t request){
    char* p=msg;
    auto literal=[&](const char* src){while(*src)*p++=*src++;};
    auto number=[&](size_t n){decimal(p,uint32_t(n));while(*p)++p;};
    literal(reason);literal("\nPOOL ");number(h.pool);literal(" CORE ");number(h.core);
    literal("\nFRAGS ");number(h.fragments);literal(" REQ ");number(request);*p=0;
}
static constexpr size_t heap_reserve=2048;
// C++17 constructs the prvalue in the member's storage. Share SDK string setup.
__attribute__((noinline,noipa)) static Button make_button(Rect r,const char* name){
    return Button{r,name};
}
__attribute__((noinline,noipa)) static void button_text(Button& b,const char* name){
    b.set_text(name);
}
class HunterView final:public View{
public:
    explicit HunterView(NavigationView& nav):nav_(nav),store_(arena_.store),setup_panel_(nav,editor_,manual_draft_,sound_draft_){
        storage_.load(arena_.state_scratch(),editor_.active,ignores_,editor_.active_filters,manual_active_,sound_active_);
        sound_draft_=sound_active_;editor_.draft=editor_.active;editor_.draft_filters=editor_.active_filters;
        add_children({&status_,&quick_,&board_,&setup_panel_,&run_,&learn_,&diag_,&setup_,&ignore_,&back_,&apply_});
        setup_panel_.hidden(true);back_.hidden(true);apply_.hidden(true);
        for(auto* b:{&run_,&learn_,&diag_,&setup_,&ignore_,&back_,&apply_})
            bind_button(*b,[this](Button& button){button_action(button);});
        if(storage_.known())status_.set("STOPPED");else status_.set("SD STATE UNKNOWN",Color::red());
        diagnostics();
    }
    ~HunterView()override{stop();if(unsaved_&&!running_&&!client_.owned())save_session();if(state_dirty_&&!running_)save_state();}
    static void operator delete(void* p) noexcept {if(p)chHeapFree(p);}
    std::string title()const override{return HUNTER_APP_NAME;}
    void focus()override{refresh_page();if(editor_.open)setup_panel_.focus();else run_.focus();}
private:
    // Shared callback type and manager; the Button identifies the action.
    __attribute__((noinline,noipa)) void button_action(Button& b){
        if(&b==&run_){if(running_)stop();else if(unsaved_)save_session();else start();}
        else if(&b==&learn_||&b==&ignore_){
            if(&b==&learn_){log_page_=!log_page_;ignore_page_=false;}
            else{ignore_page_=!ignore_page_;log_page_=false;}
            selection_.selected=0;diag_mode_=false;
            button_text(ignore_,ignore_page_?"LIST":"IGN");button_text(diag_,"DIAG");button_text(learn_,log_page_?"LIVE":"LOG");
            board_.invalidate();board_.focus();
        }
        else if(&b==&diag_){
            if(!diag_mode_){diag_mode_=true;diag_detail_=0;}else if(diag_detail_<1||(!running_&&diag_detail_<2))++diag_detail_;else diag_mode_=false;
            button_text(diag_,!diag_mode_?"DIAG":(diag_detail_==2||(running_&&diag_detail_==1))?"LIVE":"MORE");diagnostics();board_.invalidate();
        }
        else if(&b==&setup_){if(!running_){editor_.begin();manual_draft_=manual_active_;sound_draft_=sound_active_;setup_panel_.begin_edit();refresh_page();setup_panel_.focus();}}
        else if(&b==&back_){editor_.cancel();manual_draft_=manual_active_;sound_draft_=sound_active_;refresh_page();run_.focus();}
        else if(&b==&apply_){
            if(manual_draft_.valid()&&neptun_notification::valid(sound_draft_)&&editor_.apply()){manual_active_=manual_draft_;sound_active_=sound_draft_;client_.clear_view();selection_.reset();state_dirty_=true;quick_.set_dirty();refresh_page();save_state();run_.focus();}
            else setup_panel_.set_dirty();
        }
    }
    void refresh_page(){
        const bool edit=editor_.open;
        Widget* children[]={&status_,&quick_,&board_,&run_,&learn_,&diag_,&setup_,&ignore_,&setup_panel_,&back_,&apply_};
        set_dirty();
        for(unsigned i=0;i<11;++i){
            const bool visible=(i>=8)==edit;
            children[i]->hidden(!visible);
            if(visible)children[i]->set_dirty();
        }
        if(!edit)board_.invalidate();
    }
    hp::Config config(){
        const auto& s=applied_;
        if(learning_)window_=fr::slice(s.start,s.end,slice_);
        else {const auto w=plan_.at(slice_);window_={w.lo,w.hi,w.center,w.first,w.end};}
        const auto floor=arena_.baseline()[plan_.background_index(window_.lo)];hp::Config c{};
        c.frame={int64_t(window_.center)*1000,hp::fs_hz,sequence_,window_.first,window_.end};
        c.threshold_db=float(s.threshold);c.merge_khz=s.merge;c.auto_learn=0;c.sweep=total_slices_>1||learning_?1:0;
        c.gain_epoch=epoch_;c.baseline_mode=learning_?1:floor>0?2:0;c.baseline_floor=floor;return c;
    }
    void next_seq(){if(++sequence_==0)++sequence_;}
    void start(){
        if(running_||unsaved_||storage_.active()||editor_.open||client_.owned()||!editor_.active.valid())return;
        if(portapack::get_antenna_bias()||portapack::persistent_memory::config_converter()||portapack::persistent_memory::config_freq_rx_correction()!=0){status_.set("BLOCK: RX SETTINGS",Color::red());return;}
        if(diag_mode_&&diag_detail_==2){diag_detail_=0;button_text(diag_,"MORE");board_.invalidate();}
        applied_=editor_.active;const auto& s=applied_;
        neptun_f92::Range user[3]{};for(unsigned i=0;i<3;++i)user[i]={manual_active_.user[i].lo,manual_active_.user[i].hi};
        if(!plan_.build(s.start,s.end,editor_.active_filters,user,manual_active_.enabled)){status_.set("BLOCK: NO RX RANGE",Color::red());return;}
        total_slices_=s.baseline?fr::slices(s.start,s.end):plan_.total;slice_=0;hold_=false;epoch_=0;
        arena_.begin_baseline();
        learning_=s.baseline!=0;store_.reset();stop_reason_=0;archive_drained_=false;duration_=0;session_start_=chTimeNow();sweep_start_=session_start_;swt_=rate_=0;rate_ready_=false;sweep_learning_=learning_;next_seq();auto c=config();
        if(!client_.prepare(c)){status_.set("BLOCK: M4",Color::red());return;}
        // Establish a committed header before enabling acquisition.
        const bool header_ok=storage_.begin_session(s,arena_.prefix_scratch(),ignores_,editor_.active_filters,manual_active_,sound_active_,fac::version);
        arena_.begin_baseline(); // restore the active union member before RX
        if(!header_ok){unsaved_=storage_.active();stop_reason_=8;button_text(run_,unsaved_?"SAVE":"START");status_.set("BLOCK: SD JOURNAL",Color::red());return;}
        unsaved_=true;
        if(!client_.load()){stop_reason_=16;save_session();status_.set("BLOCK: M4",Color::red());return;}
        session_start_=chTimeNow();sweep_start_=session_start_;
        auto& rx=portapack::receiver_model;saved_center_=rx.target_frequency();saved_rate_=rx.sampling_rate();saved_bw_=rx.baseband_bandwidth();saved_mode_=rx.modulation();saved_lna_=rx.lna();saved_vga_=rx.vga();saved_amp_=rx.rf_amp();
        rx.set_modulation(ReceiverModel::Mode::SpectrumAnalysis);rx.set_sampling_rate(hp::fs_hz);rx.set_baseband_bandwidth(12000000);
        rx.set_rf_amp(s.amp!=0);rx.set_lna(uint8_t(s.lna));rx.set_vga(uint8_t(s.vga));rx.set_hidden_offset(0);rx.set_target_frequency(c.frame.center_hz);rx.enable();radio_=true;
        chThdSleepMilliseconds(20);dma_base_=shared_memory.m4_dma_xfr_count;last_progress_=chTimeNow();
        const auto rtc_before=hm::archive_clock_now();
        if(rx.target_frequency()!=c.frame.center_hz||rx.sampling_rate()!=hp::fs_hz||!client_.bind()){stop_reason_|=16;stop();status_.set("BIND ERROR",Color::red());return;}
        // M4 first-bind origin lies within the two RTC reads if RTC is stable.
        // Stage only; never perform SD I/O while the producer is active.
        if(!storage_.stage_origin(rtc_before,hm::archive_clock_now())){stop_reason_|=8;stop();status_.set("ORIGIN LOG ERROR",Color::red());return;}
        audio_gate_.clear();audio_owned_=sound_active_!=neptun_notification::Mode::off;
        if(audio_owned_){audio::set_rate(audio::Rate::Hz_24000);audio::output::start();last_audio_=uint32_t(chTimeNow())-MS2ST(500);}
        selection_.reset();board_revision_=0;pause_ms_=tune_ms_=bind_ms_=0;board_.collecting=running_=true;unsaved_=true;request_=false;last_processed_=0;last_=last_progress_;status_.set("WAIT RX",Color::yellow());button_text(run_,"STOP");board_.invalidate();diagnostics();
    }
    hm::DrainResult ingest(bool quiescent){
        const bool listen=audio_owned_&&running_&&!learning_&&!audio_gate_.pending&&uint32_t(chTimeNow()-last_audio_)>=MS2ST(500);
        return hm::drain_archive(client_,storage_,store_,applied_.merge,quiescent,board_pending_,[&](const hp::Observation& e){
            if(listen)audio_gate_.consider(e,store_,applied_.merge,ignores_,editor_.active_filters,manual_active_);
        },&ignores_,storage_.known());
    }
    // An ordinary observation gap is an archive-quality flag, not a hardware fault.
    // Store, I/O, IPC and RX errors retain the existing fail-stop paths.
    uint8_t fatal_loss_causes()const{return uint8_t(store_.omitted?4:0);}
    bool drain_ok(hm::DrainResult r){
        if(r==hm::DrainResult::drained||r==hm::DrainResult::needs_quiet)return true;
        stop_reason_|=r==hm::DrainResult::invalid?4:8;return false;
    }
    void coverage(){
        const auto& m=client_.model();if(!m.available)return;const auto& r=m.status;
        if(r.settings_id!=sequence_||!r.processed||r.processed==board_revision_||learning_)return;
        board_revision_=r.processed;
        const bool complete=r.raw_valid&&(r.state==hp::State::survey||r.state==hp::State::measuring)&&!r.omitted&&!client_.event_losses()&&!store_.omitted;
        if(store_.coverage(window_.lo,window_.hi,epoch_,r.processed,applied_.merge,complete))board_pending_=true;
    }
    bool apply_live(){
        if(!request_)return false;
        const bool gain=editor_.active.lna!=applied_.lna||editor_.active.vga!=applied_.vga;
        const bool threshold=editor_.active.threshold!=applied_.threshold;
        applied_=editor_.active;if(gain)++epoch_;request_=false;
        if(gain||threshold){(void)store_.unknown();board_pending_=true;}
        if(gain){for(auto& v:arena_.baseline())v=0;
            auto& rx=portapack::receiver_model;rx.set_lna(uint8_t(applied_.lna));rx.set_vga(uint8_t(applied_.vga));}
        quick_.set_dirty();return gain||threshold;
    }
    void advance(bool same_slice=false){
        if(!running_)return;
        if(!same_slice&&total_slices_<2&&!learning_)return;
        uint32_t t=chTimeNow();
        if(!client_.pause()){stop_reason_|=16;stop();status_.set("PAUSE ERROR",Color::red());return;}
        pause_ms_=uint32_t(chTimeNow()-t);
        if(!drain_ok(ingest(true))){stop();return;}coverage();
        if(const auto cause=fatal_loss_causes()){stop_reason_|=cause;stop();return;}
        // Producer paused and drained: all queued IQ belongs to the previous list.
        if(board_.change.pending()){
            if(board_.change.apply(ignores_)){
                state_dirty_=board_pending_=true;selection_.reset();
                status_.set("IGNORE APPLIED",Color::green());
            }else status_.set("IGNORE NOT APPLIED",Color::red());
        }
        const bool was_learning=learning_;
        if(learning_&&client_.model().available){
            const auto& r=client_.model().status;
            if(hm::learned(r,sequence_))arena_.baseline()[slice_]=r.baseline_floor;
        }
        const auto old_epoch=epoch_;const bool settings_changed=apply_live();
        const bool relearn=epoch_!=old_epoch&&applied_.baseline;
        if(relearn){learning_=sweep_learning_=true;total_slices_=fr::slices(applied_.start,applied_.end);slice_=0;rate_ready_=false;sweep_start_=chTimeNow();same_slice=false;}
        else if(!same_slice){slice_=(slice_+1)%total_slices_;if(!slice_){
            static_assert(CH_FREQUENCY==1000,"SWT tick unit must be ms");
            const auto now=chTimeNow();swt_=uint32_t(now-sweep_start_);sweep_start_=now;
            rate_ready_=!sweep_learning_&&total_slices_>1&&swt_;
            if(rate_ready_)rate_=hm::sweep_rate(0,plan_.bandwidth,swt_);
            learning_=false;sweep_learning_=false;total_slices_=plan_.total;
        }}
        next_seq();auto c=config();auto& rx=portapack::receiver_model;
        t=chTimeNow();if(!same_slice&&rx.target_frequency()!=c.frame.center_hz){
            radio::set_fast_retune(true);
            rx.set_target_frequency(c.frame.center_hz);
            radio::set_fast_retune(false);
            chThdSleepMilliseconds(3);
        }tune_ms_=uint32_t(chTimeNow()-t);
        t=chTimeNow();if(rx.target_frequency()!=c.frame.center_hz||!client_.reconfigure(c)){stop_reason_|=16;stop();status_.set("RETUNE ERROR",Color::red());return;}bind_ms_=uint32_t(chTimeNow()-t);
        // The old FIFO was drained while paused. Record the new settings only
        // after successful bind, before consuming any new-generation observation.
        if(settings_changed&&!storage_.stage_live_settings(sequence_,epoch_,applied_)){stop_reason_|=8;stop();status_.set("SETTINGS LOG ERROR",Color::red());return;}
        if(was_learning&&!learning_){status_.set("WAIT RX",Color::yellow());board_.invalidate();board_pending_=true;last_progress_=chTimeNow();}
    }
    void captured(const SpecAnCapturedMessage& m){if(m.gen==hp::private_generation&&m.seq==sequence_)advance();}
    // Draw the stopped-side progress status synchronously before blocking FatFs.
    // Never paint the detached view during destructor cleanup.
    __attribute__((noinline,noipa)) void saving(const char* msg){
        status_.set(msg,Color::yellow());
        if(parent()&&!hidden()&&!status_.hidden()){Painter p;status_.paint(p);}
    }
    bool save_state(){
        if(!state_dirty_||running_)return true;
        saving("SD: SAVING STATE...");
        if(storage_.save(arena_.state_scratch(),editor_.active,ignores_,editor_.active_filters,manual_active_,sound_active_)){state_dirty_=false;status_.set("SD STATE SAVED",Color::green());return true;}
        char msg[]="STATE SD ERROR 0/00";
        digits(msg+15,1,storage_.state_stage());digits(msg+17,2,storage_.state_result());status_.set(msg,Color::red());return false;
    }
    void save_session(){
        if(running_||client_.owned()||!unsaved_)return;
        saving("SD: SAVING LOG...");
        if(!archive_drained_){
            const auto r=ingest(true);archive_drained_=r==hm::DrainResult::drained;(void)drain_ok(r);stop_reason_|=fatal_loss_causes();
            (void)store_.unknown();board_.set_dirty();
        }
        if(archive_drained_&&storage_.finish_quiescent(duration_,client_.event_losses(),store_.omitted,client_.live().detector_omitted,stop_reason_)){
            unsaved_=false;button_text(run_,"START");
            const bool incomplete=client_.event_losses()||client_.live().detector_omitted||store_.omitted;
            // Settings save may change the status line. Render the session outcome
            // afterwards, preserving an explicit settings failure if it occurred.
            if(save_state()){
                if(stop_reason_){char msg[]="LOG SAVED / STOP CODE 00";digits(msg+sizeof(msg)-3,2,stop_reason_);status_.set(msg,Color::red());}
                else status_.set(incomplete?"LOG SAVED / INCOMPLETE":"LOG SAVED",incomplete?Color::yellow():Color::green());
            }
        }else{button_text(run_,"SAVE");status_.set(storage_.recovery_required()?"SD RECOVERY / RAM KEPT":"SD ERROR / RAM KEPT",Color::red());}
    }
    void stop(){
        if(!running_&&!radio_&&!client_.owned())return;
        audio_gate_.clear();
        if(audio_owned_)audio::output::mute(); // clock remains running until the DMA owner retires
        client_.retire();
        if(audio_owned_){audio::output::stop();audio_owned_=false;}
        stop_reason_|=fatal_loss_causes();(void)store_.unknown();
        if(radio_){last_dma_=shared_memory.m4_dma_xfr_count-dma_base_;last_missed_=shared_memory.m4_buffer_missed;
            auto& rx=portapack::receiver_model;rx.disable();rx.set_target_frequency(saved_center_);rx.set_modulation(saved_mode_);rx.set_sampling_rate(saved_rate_);rx.set_baseband_bandwidth(saved_bw_);rx.set_rf_amp(saved_amp_);rx.set_lna(saved_lna_);rx.set_vga(saved_vga_);radio_=false;}
        board_.change={};board_.collecting=false;running_=false;hold_=false;duration_=uint32_t(chTimeNow()-session_start_);status_.set("STOPPED");button_text(run_,"START");diagnostics();board_.set_dirty();if(unsaved_)save_session();else save_state();
    }
    void diagnostics(){
        diag_data_.stop_reason=stop_reason_;const auto& l=client_.live();if(radio_){last_dma_=shared_memory.m4_dma_xfr_count-dma_base_;last_missed_=shared_memory.m4_buffer_missed;}
        if(!diag_mode_)return;
        const char* labels;
        uint32_t values[8];
        const bool heap=diag_detail_==2&&!running_;
        if(heap){
            const auto h=heap_snapshot();
            labels=heap_labels;
            values[0]=h.pool;
            values[1]=h.core;
            values[2]=h.total();
            values[3]=h.fragments;
            values[4]=sizeof(HunterView);
            values[5]=sizeof(ViewArena);
            values[6]=heap_reserve;
            values[7]=0;
        }else if(diag_detail_){
            labels=loss_labels;
            values[0]=l.detector_omitted;
            values[1]=client_.event_losses();
            values[2]=store_.omitted;
            values[3]=pause_ms_;
            values[4]=tune_ms_;
            values[5]=bind_ms_;
            values[6]=l.processed;
            values[7]=l.captured;
        }else{
            labels=dsp_labels;
            values[0]=swt_;
            values[1]=l.dsp_cycles;
            values[2]=l.dsp_max;
            values[3]=l.latency_max_ms;
            values[4]=hp::saturating_add(hp::saturating_add(l.drop_cursor,l.drop_time),l.drop_format);
            values[5]=l.drop_busy;
            values[6]=l.cancelled;
            values[7]=hp::saturating_add(hp::saturating_add(client_.event_losses(),store_.omitted),l.detector_omitted);
        }
        for(unsigned i=0;i<8;++i){
            auto* out=diag_data_.line[i];
            const auto n=std::strlen(labels);
            std::memset(out,' ',21);std::memcpy(out,labels,n);labels+=n+1;
            count6(out+21,values[i]);out[27]=0;
        }
        if(heap)std::memcpy(diag_data_.line[7]+21,"N/A   ",6);
        board_pending_=true;
    }
    void tick(){
        if(!running_){if(board_pending_){board_pending_=false;board_.set_dirty();}return;}
        const bool updated=client_.poll();const auto drained=ingest(false);
        if(!drain_ok(drained)){stop();return;}
        // Backpressure: only pause via the existing proven retirement guard.
        // No SD I/O in a running capture, and no pop of an unbuffered event.
        if(drained==hm::DrainResult::needs_quiet){advance(true);if(!running_)return;}
        if(learning_&&client_.model().available&&hm::learned(client_.model().status,sequence_)){advance();if(!running_)return;}
        else if(updated&&total_slices_==1)coverage();
        if(const auto cause=fatal_loss_causes()){stop_reason_|=cause;stop();return;}
        if((board_.change.pending()||request_)&&total_slices_==1){advance(true);if(!running_)return;}
        if(audio_gate_.ready(store_,applied_.merge,applied_.threshold,epoch_,ignores_,editor_.active_filters,manual_active_)){
            if(audio_owned_&&client_.owned()&&shared_memory.baseband_ready&&!shared_memory.baseband_message&&!shared_memory.m4_panic_msg[0]){
                last_audio_=chTimeNow();
                const bool two=sound_active_==neptun_notification::Mode::two_tone;
                baseband::request_audio_beep(two?800u:1000u,24000u,two?120u:80u);
            }
        }
        const auto now=chTimeNow();if(now-last_<MS2ST(100))return;last_=now;const auto& l=client_.live();
        if(l.processed!=last_processed_){last_processed_=l.processed;last_progress_=now;}
        const bool stalled=now-last_progress_>=MS2ST(1000);
        if(shared_memory.m4_panic_msg[0])status_.set("M4 PANIC",Color::red());
        else if(!uint32_t(shared_memory.m4_dma_xfr_count-dma_base_))status_.set("WAIT DMA",stalled?Color::red():Color::yellow());
        else if(!l.captured)status_.set("NO VALID IQ / DIAG",Color::red());
        else if(!l.processed||stalled){if(store_.unknown())board_pending_=true;status_.set("DSP STALLED",Color::red());}
        else if(board_.change.pending())status_.set("IGNORE PENDING",Color::yellow());
        else if(!learning_&&client_.model().available&&client_.model().status.state==hp::State::learning)
            status_.set("NO REFERENCE / LEARN",Color::yellow());
        else if(l.invalid==l.processed)status_.set("INVALID IQ POWER",Color::red());
        else if(learning_){
            char s[]="LEARN 00/16 GEN OFF";digits(s+6,2,l.reference_count);status_.set(s,Color::yellow());
        }else if(total_slices_>1){
            char s[]="RX SWEEP ------ MHz/s";if(rate_ready_)count6(s+9,rate_);
            const bool incomplete=client_.event_losses()||l.detector_omitted;
            if(incomplete)std::memcpy(s+3,"LOSS ",5);
            status_.set(s,incomplete?Color::yellow():Color::green());
        }else{const bool incomplete=client_.event_losses()||l.detector_omitted;
            status_.set(incomplete?"RX LOCAL / INCOMPLETE":"RX SURVEY / LOCAL",incomplete?Color::yellow():Color::green());}
        diagnostics();if(board_pending_){board_pending_=false;board_.set_dirty();}
    }
    NavigationView& nav_;hp::Client client_{};hm::Editor editor_{};hm::Selection selection_{};DiagData diag_data_{};
    ViewArena arena_{};hm::TopSessionStore& store_;hm::IgnoreList ignores_{};hm::SharedArchiveStorage storage_{};hm::Settings applied_{};hm::ManualFilters manual_active_{},manual_draft_{};neptun_notification::Mode sound_active_=neptun_notification::Mode::off,sound_draft_=neptun_notification::Mode::off;
    uint32_t epoch_=0,session_start_=0,sweep_start_=0,swt_=0,duration_=0,rate_=0;
    bool rate_ready_=false,sweep_learning_=false;
    bool audio_owned_=false;hm::AudioGate audio_gate_{};uint32_t last_audio_=0;
    bool request_=false,state_dirty_=false,ignore_page_=false,log_page_=false,unsaved_=false,learning_=false;
    uint8_t diag_detail_=0;
    uint8_t stop_reason_=0;bool archive_drained_=false;
    uint32_t pause_ms_=0,tune_ms_=0,bind_ms_=0;
    bool running_=false,radio_=false,board_pending_=false,diag_mode_=false,hold_=false;
    uint32_t last_=0,dma_base_=0,last_dma_=0,last_missed_=0,last_processed_=0,last_progress_=0,sequence_=0,slice_=0,total_slices_=0,board_revision_=0;
    neptun_f92::RxPlan plan_{};fr::Slice window_{};
    rf::Frequency saved_center_=0;uint32_t saved_rate_=0,saved_bw_=0;ReceiverModel::Mode saved_mode_=ReceiverModel::Mode::SpectrumAnalysis;uint8_t saved_lna_=0,saved_vga_=0;bool saved_amp_=false;
    TextLine status_{{4,0,232,16}};
    QuickPanel quick_{editor_,request_,state_dirty_,board_pending_};
    Board board_{store_,selection_,editor_,manual_active_,diag_mode_,diag_detail_,diag_data_,ignores_,ignore_page_,log_page_,state_dirty_,epoch_};
    SetupPanel setup_panel_;
    Button back_=make_button({4,246,110,32},"BACK"),apply_=make_button({126,246,110,32},"APPLY");
    Button run_=make_button({2,260,46,26},"START"),learn_=make_button({50,260,46,26},"LOG"),diag_=make_button({98,260,46,26},"DIAG"),setup_=make_button({146,260,46,26},"SET"),ignore_=make_button({194,260,44,26},"IGN");
    MessageHandlerRegistration frame_handler{Message::ID::DisplayFrameSync,[this](const Message* const){tick();}};
    MessageHandlerRegistration capture_handler{Message::ID::SpecAnCaptured,[this](const Message* const m){captured(*static_cast<const SpecAnCapturedMessage*>(m));}};
};
// The heap request itself must not use the fatal operator new path.
template<size_t N> struct ViewBudget {static_assert(N<=14u*1024u,"M0 view exceeds unchanged 14 KiB runtime budget");};
static_assert(sizeof(ViewBudget<sizeof(HunterView)>)>0,"instantiate exact ARM allocation budget");
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.runtime_budget")))
static const volatile uint32_t runtime_budget[3]={sizeof(HunterView),sizeof(ViewArena),
    0};
void initialize_app(NavigationView& nav){
    const auto before=heap_snapshot();const size_t free_before=before.total();
    const size_t pages_bytes=runtime_budget[2];
    if(free_before<runtime_budget[0]+pages_bytes+heap_reserve+16){
        if(free_before>=heap_reserve){char msg[96];memory_report(msg,"RAM LOW",before,runtime_budget[0]);nav.display_modal("HUNTER",msg);}
        return;
    }
    void* raw=chHeapAlloc(nullptr,runtime_budget[0]);
    if(!raw){const auto h=heap_snapshot();if(h.total()>=heap_reserve){char msg[96];memory_report(msg,"RAM ALLOC FAIL",h,runtime_budget[0]);nav.display_modal("HUNTER",msg);}return;}
    if(available_heap()<heap_reserve){chHeapFree(raw);nav.display_modal("HUNTER","RAM LOW");return;}
    auto* view=::new(raw) HunterView(nav);
    // Constructor allocates SDK child storage/callbacks as well as the view.
    // Recheck reserve before ownership transfer to NavigationView.
    if(available_heap()<heap_reserve){delete view;if(available_heap()>=heap_reserve)nav.display_modal("HUNTER","RAM LOW AFTER INIT");return;}
    (void)push_owned(nav,view);
}
}
extern "C" {
__attribute__((section(".external_app.app_neptun_ui_lab.application_information"),used))
application_information_t _application_information_neptun_ui_lab={
    (uint8_t*)0,ui::external_app::neptun_ui_lab::initialize_app,CURRENT_HEADER_VERSION,VERSION_MD5,HUNTER_APP_NAME,
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v,app_location_t::UTILITIES,-1,{'H','P','0','8'},0};
}
