// SPDX-License-Identifier: GPL-2.0-or-later
// HLOG F2: observation browser and explicit single-file operations; M0 only.
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_painter.hpp"
#include "ui_navigation.hpp"
#include "ui_textentry.hpp"
#include "ui_alphanum.hpp"
#include "external_app.hpp"
#include "ch.h"
#include "hlog_fat_source.hpp"
#include "hlog_browser.hpp"
#include <cstring>
#include <new>
namespace ui::external_app::neptun_ui_lab {
static constexpr size_t heap_reserve=2048;
static size_t free_heap(){size_t pool=0;chHeapStatus(nullptr,&pool);return pool+chCoreStatus();}
__attribute__((noinline,noipa)) static View* push_owned(NavigationView& nav,View* view){return nav.push_view(std::unique_ptr<View>(view));}
class Page final:public Widget {
public:
    explicit Page(NavigationView& nav):Widget({0,0,240,280}),nav_(nav){set_focusable(true);}
    void begin(){reload_files();}
    void on_focus() override{set_dirty();}
    bool on_key(KeyEvent key) override{
        if(key==KeyEvent::Back){back();return true;}
        if(key==KeyEvent::Select){activate();return true;}
        if(key==KeyEvent::Up||key==KeyEvent::Left){if(field_)--field_;else field_=max_field();set_dirty();return true;}
        if(key==KeyEvent::Down||key==KeyEvent::Right){field_=field_==max_field()?0:field_+1;set_dirty();return true;}
        return false;
    }
    bool on_encoder(EncoderEvent delta) override{
        if(!delta)return true;
        if(mode_==Mode::files&&field_==0)move_file(delta);
        else if(mode_==Mode::records&&field_==0){if(!view_.move(source_,delta)){error_=Error::read;mode_=Mode::files;reload_files(false);} }
        else if(mode_==Mode::records&&field_==1)detail_=!detail_;
        else if(mode_==Mode::changes&&field_==0)move_change(delta);
        else if(mode_==Mode::confirm)field_=field_?0:1;
        set_dirty();return true;
    }
    bool on_touch(TouchEvent t) override{
        const int x=t.point.x()-screen_rect().left(),y=t.point.y()-screen_rect().top();
        const bool inside=x>=0&&x<240&&y>=0&&y<280;
        const unsigned action=inside&&y>=248?(mode_==Mode::confirm?unsigned(x>=120):action_start()+unsigned(x)/60):UINT32_MAX;
        if(t.type==TouchEvent::Type::End){const bool run=touch_armed_&&mode_==touch_mode_&&action==touch_field_&&field_==action;touch_armed_=false;if(run)activate();return true;}
        if(t.type==TouchEvent::Type::Move){if(mode_!=touch_mode_||action!=touch_field_)touch_armed_=false;return true;}
        touch_armed_=false;if(!inside)return false;focus();
        if(action!=UINT32_MAX){field_=action;touch_mode_=mode_;touch_field_=field_;touch_armed_=true;set_dirty();return true;}
        if(mode_==Mode::confirm)return true;
        if(mode_==Mode::files&&y>=16&&y<160){const unsigned n=unsigned(y-16)/16;if(n<files_used_){field_=0;file_index_=file_first_+n;preview_file();}}
        else if(mode_==Mode::records&&y>=32&&y<208){const unsigned n=unsigned(y-32)/16;if(n<view_.count()){field_=0;const int d=int(n)-int(view_.selected().ordinal-view_.first());if(!view_.move(source_,d)){error_=Error::read;mode_=Mode::files;reload_files(false);}}}
        else if(mode_==Mode::records&&y>=208&&y<240){field_=1;detail_=!detail_;}
        set_dirty();return true;
    }
    void paint(Painter& p) override{
        const auto r=screen_rect();p.fill_rectangle(r,Color::black());
        if(mode_==Mode::files)paint_files(p);
        else if(mode_==Mode::records)paint_records(p);
        else if(mode_==Mode::info)paint_info(p);
        else if(mode_==Mode::changes)paint_changes(p);
        else paint_confirm(p);
    }
private:
    enum class Mode:uint8_t{files,records,info,changes,confirm};
    enum class Error:uint8_t{none,directory,invalid,read,close,rename,remove,ram};
    Mode mode_=Mode::files,touch_mode_=Mode::files;Error error_=Error::none;unsigned field_=0,touch_field_=0;bool touch_armed_=false;
    unsigned action_start()const{return mode_==Mode::records?2:(mode_==Mode::files||mode_==Mode::changes?1:0);}
    unsigned max_field()const{return mode_==Mode::confirm?1:action_start()+3;}
    const char* selected_name()const{return files_used_&&file_index_>=file_first_&&file_index_-file_first_<files_used_?files_[file_index_-file_first_].text:nullptr;}
    void reload_files(bool clear_error=true,const char* keep_name=nullptr){
        if(clear_error)error_=Error::none;
        preview_={};files_used_=0;mode_=Mode::files;field_=0;
        if(!source_.close()){error_=Error::close;set_dirty();return;}
        file_first_=file_index_/HlogSource::list_capacity*HlogSource::list_capacity;
        uint32_t found=UINT32_MAX;
        if(!source_.list(file_first_,files_,files_used_,files_total_,keep_name,&found)){error_=Error::directory;set_dirty();return;}
        if(found!=UINT32_MAX)file_index_=found;
        if(files_total_&&(file_index_>=files_total_||file_index_<file_first_||file_index_-file_first_>=files_used_)){if(file_index_>=files_total_)file_index_=files_total_-1;file_first_=file_index_/HlogSource::list_capacity*HlogSource::list_capacity;
            if(!source_.list(file_first_,files_,files_used_,files_total_)){error_=Error::directory;set_dirty();return;}}
        if(!files_total_)file_index_=0;
        preview_file();set_dirty();
    }
    void preview_file(){
        preview_={};const char* name=selected_name();if(!name)return;
        if(source_.open(name)){(void)preview_.read(source_);if(!source_.close())error_=Error::close;}
        else if(!source_.close())error_=Error::close;
    }
    void move_file(int32_t d){
        if(!files_total_)return;
        const int64_t n=int64_t(file_index_)+d;const uint32_t dest=n<0?0:(n>=files_total_?files_total_-1:uint32_t(n));
        if(dest==file_index_)return;
        file_index_=dest;error_=Error::none;
        if(dest<file_first_||dest-file_first_>=files_used_)reload_files();else preview_file();
    }
    void open_log(){const char* name=selected_name();if(!name)return;error_=Error::none;
        if(!source_.open(name)||!view_.open(source_)){(void)source_.close();error_=Error::invalid;set_dirty();return;}
        mode_=Mode::info;field_=0;detail_=false;absolute_=false;change_first_=0;change_count_=0;set_dirty();
    }
    void begin_rename(){const char* name=selected_name();if(!name)return;
        if(!source_.close()){error_=Error::close;set_dirty();return;}
        // Stock keyboard owns its child View and string reference until dismissed.
        // Do not open it if the conservative keyboard allocation headroom is absent.
        if(free_heap()<heap_reserve+sizeof(AlphanumView)+1024){error_=Error::ram;set_dirty();return;}
        std::strcpy(action_name_,name);rename_text_.assign(name+7,std::strlen(name)-11);
        text_prompt(nav_,rename_text_,HlogSource::name_capacity-12,ENTER_KEYBOARD_MODE_ALPHA,
            [this](std::string& stem){rename_done(stem);});
    }
    void rename_done(const std::string& stem){
        char name[HlogSource::name_capacity]{};const size_t n=stem.size();
        if(!n||n>sizeof(name)-12){error_=Error::rename;set_dirty();return;}
        std::memcpy(name,"HUNTER_",7);std::memcpy(name+7,stem.data(),n);std::memcpy(name+7+n,".nhj",5);
        // Embedded NUL or traversal characters are rejected by the scoped transport.
        if(std::strlen(name)!=n+11||!source_.rename_log(action_name_,name)){error_=Error::rename;set_dirty();return;}
        reload_files(true,name); // retain renamed file even if directory order changes.
    }
    void begin_delete(){const char* name=selected_name();if(!name)return;std::strcpy(action_name_,name);mode_=Mode::confirm;field_=0;set_dirty();}
    void confirm_delete(){const bool yes=field_==1;mode_=Mode::files;field_=0;
        if(yes){if(!source_.delete_log(action_name_)){error_=Error::remove;set_dirty();return;}reload_files();}else set_dirty();}
    void back(){if(mode_==Mode::confirm){mode_=Mode::files;field_=0;set_dirty();}else if(mode_==Mode::files){nav_.pop();}else if(mode_==Mode::info||mode_==Mode::changes){mode_=Mode::records;field_=0;set_dirty();}else reload_files();}
    void activate(){
        if(mode_==Mode::confirm){confirm_delete();return;}
        if(mode_==Mode::files){if(field_<=1)open_log();else if(field_==2)begin_rename();else if(field_==3)begin_delete();else nav_.pop();return;}
        if(mode_==Mode::records){if(field_==0||field_==1)detail_=!detail_;else if(field_==2)reload_files();else if(field_==3){mode_=Mode::info;field_=0;}else if(field_==4)absolute_=!absolute_;else {nav_.pop();return;}}
        else if(mode_==Mode::info){if(field_==0){mode_=Mode::records;field_=0;}else if(field_==1){mode_=Mode::changes;field_=0;load_changes(0);}else if(field_==2)reload_files();else {nav_.pop();return;}}
        else if(mode_==Mode::changes){if(field_==0){move_change(1);}else if(field_==1){mode_=Mode::info;field_=0;}else if(field_==2){mode_=Mode::records;field_=0;}else if(field_==3)reload_files();else {nav_.pop();return;}}
        set_dirty();
    }
    // Changes are separate from the observation table. They store epoch, not RTC.
    void load_changes(uint32_t first){change_count_=0;change_first_=first;uint32_t seen=0;hm::ArchiveFrame f{};
        for(uint32_t i=3;i<view_.info().frames-1;++i){if(!source_.read_at(i,f)){error_=Error::read;break;}if((hm::ArchiveEntry::get(f.bytes)&255)!=hm::ArchiveFrame::live_settings)continue;
            if(!f.valid(hm::ArchiveFrame::live_settings,i)){error_=Error::read;break;}
            if(seen++<first)continue;
            changes_[change_count_++]=f;if(change_count_==8)break;}
    }
    void move_change(int32_t d){const uint32_t total=view_.info().settings_changes;if(!total)return;const int64_t n=int64_t(change_first_)+d;const uint32_t dest=n<0?0:(n>=total?total-1:uint32_t(n));if(dest!=change_first_)load_changes(dest);}
    void rect(Painter& p,int x,int y,int w,int h,Color c){const auto r=screen_rect();p.fill_rectangle({Coord(r.left()+x),Coord(r.top()+y),Coord(w),Coord(h)},c);}
    void text(Painter& p,int x,int y,const char* s,Color c=Color::white(),Color bg=Color::black()){
        const auto r=screen_rect();if(x>=240||y<0||y>264)return;
        const size_t n=std::strlen(s),max=unsigned(240-x)/8;p.draw_string({Coord(r.left()+x),Coord(r.top()+y)},style().font,c,bg,std::string_view(s,n<max?n:max));}
    void number(Painter& p,int x,int y,uint32_t v,unsigned width,Color c=Color::white(),Color bg=Color::black()){
        char s[12];hlog_unsigned(s,width,v);s[width]=0;text(p,x,y,s,c,bg);}
    void buttons(Painter& p,const char* a,const char* b,const char* c,const char* d){const char* labels[]={a,b,c,d};
        for(unsigned i=0;i<4;++i){const bool active=field_==action_start()+i;const auto bg=active?Color::white():Color::dark_cyan();const auto fg=active?Color::black():Color::white();rect(p,i*60+1,248,58,32,bg);text(p,i*60+(60-int(std::strlen(labels[i]))*8)/2,256,labels[i],fg,bg);}}
    void heading(Painter& p,const char* label){rect(p,0,0,240,16,Color::dark_cyan());text(p,0,0,label,Color::white(),Color::dark_cyan());}
    void label(Painter& p,int y,const char* key,const char* val,int x=64,Color c=Color::white()){text(p,0,y,key,Color::cyan());text(p,x,y,val,c);}
    void error_line(Painter& p,int y){const char* s="";if(error_==Error::directory)s="DIRECTORY ERROR";else if(error_==Error::invalid)s="INVALID / INCOMPLETE NHJ";else if(error_==Error::read)s="READ / CRC ERROR";else if(error_==Error::close)s="CLOSE ERROR";else if(error_==Error::rename)s="RENAME FAILED / EXISTS";else if(error_==Error::remove)s="DELETE FAILED";else if(error_==Error::ram)s="RAM LOW: KEYBOARD";text(p,0,y,s,Color::red());}
    void paint_files(Painter& p){heading(p,"NHJ LOGS");number(p,104,0,files_total_?file_index_+1:0,8,Color::white(),Color::dark_cyan());text(p,168,0,"/",Color::white(),Color::dark_cyan());number(p,176,0,files_total_,8,Color::white(),Color::dark_cyan());
        for(unsigned i=0;i<files_used_;++i){const bool sel=file_first_+i==file_index_;const auto bg=sel?Color::dark_blue():Color::black();rect(p,0,16+i*16,232,16,bg);
            const char* s=files_[i].text+7;const unsigned n=std::strlen(s)-4;char leaf[29]{};const unsigned keep=n>28?27:n;std::memcpy(leaf,s,keep);if(n>28)leaf[27]='~';text(p,0,16+i*16,leaf,Color::white(),bg);}
        if(files_total_>files_used_){rect(p,236,16,4,144,Color::dark_cyan());const unsigned y=unsigned(uint64_t(file_first_)*144/files_total_);unsigned h=unsigned(uint64_t(files_used_)*144/files_total_);if(h<3)h=3;rect(p,236,16+y,4,h>144-y?144-y:h,Color::white());}
        if(field_==0)rect(p,232,16,2,144,Color::cyan());
        rect(p,0,160,240,1,Color::cyan());
        if(preview_.valid)text(p,0,160,"PREVIEW / NOT FULL CRC",Color::cyan());
        if(error_!=Error::none)error_line(p,224);
        else if(!files_total_)text(p,0,176,"NO NHJ FILES",Color::yellow());
        else if(!preview_.valid)text(p,0,176,"NO VALID SUMMARY",Color::yellow());
        if(preview_.valid){char t[18];hlog_stamp(t,preview_.start);label(p,176,"START",t,64,Color::yellow());hlog_stamp(t,preview_.end);label(p,192,"~END",t,64,Color::yellow());text(p,0,208,"RECORDS",Color::cyan());number(p,64,208,preview_.observations,10);if(error_==Error::none){char dur[10];hlog_time(dur,preview_.duration);label(p,224,"DUR (s)",dur,64,Color::yellow());}}
        buttons(p,"OPEN","REN","DEL","EXIT");
    }
    HlogStamp observation_stamp(uint32_t ms)const{const auto& i=view_.info();if(!i.has_origin)return {};HlogStamp origin{i.origin.word(0),i.origin.word(1)};if(!stamp_valid(origin))return {};return stamp_add(origin,ms/1000);}
    void paint_records(Painter& p){heading(p,"REC");number(p,32,0,view_.selected().ordinal,10,Color::white(),Color::dark_cyan());text(p,112,0,"/",Color::white(),Color::dark_cyan());number(p,120,0,view_.info().observations,10,Color::white(),Color::dark_cyan());
        text(p,0,16,absolute_?"~RTC":"t(s)",Color::yellow());text(p,80,16,"MHz",Color::cyan());text(p,144,16,"dBFS",Color::green());text(p,200,16,"BWk");
        if(!view_.count())text(p,0,32,"NO OBSERVATIONS",Color::yellow());
        for(unsigned j=0;j<view_.count();++j){const auto& row=view_.row(j);const auto& f=row.frame;const int y=32+j*16;const auto bg=row.ordinal==view_.selected().ordinal?Color::dark_blue():Color::black();rect(p,0,y,240,16,bg);
            char t[10],freq[9],db[7];if(absolute_){char s[18];hlog_stamp(s,observation_stamp(f.word(1)));t[0]='~';std::memcpy(t+1,s+9,8);t[9]=0;}else hlog_time(t,f.word(1));
            hlog_freq(freq,f.word(0));hlog_db(db,hm::ArchiveEntry::signed32(f.word(5)));text(p,0,y,t,Color::yellow(),bg);text(p,80,y,freq,Color::cyan(),bg);text(p,144,y,db,Color::green(),bg);if(f.word(2))number(p,200,y,f.word(2),5,Color::white(),bg);else text(p,216,y,"---",Color::white(),bg);}
        if(field_==0)rect(p,74,32,2,176,Color::cyan());
        rect(p,0,208,240,1,Color::cyan());
        if(view_.selected().ordinal){const auto& f=view_.selected().frame;const auto bg=field_==1?Color::dark_blue():Color::black();rect(p,0,209,240,31,bg);
            if(!detail_){char db[7];hlog_db(db,hm::ArchiveEntry::signed32(f.word(6)));text(p,0,208,"BG",Color::cyan(),bg);text(p,24,208,db,Color::white(),bg);text(p,80,208,"D",Color::cyan(),bg);const int64_t d=int64_t(hm::ArchiveEntry::signed32(f.word(5)))-hm::ArchiveEntry::signed32(f.word(6));hlog_db(db,d>INT32_MAX?INT32_MAX:(d<INT32_MIN?INT32_MIN:int32_t(d)));text(p,96,208,db,Color::green(),bg);text(p,152,208,"BIN",Color::cyan(),bg);number(p,176,208,f.word(7)&65535,5,Color::white(),bg);text(p,0,224,"FRAME",Color::cyan(),bg);number(p,40,224,f.word(4),10,Color::white(),bg);text(p,128,224,"MERGE",Color::cyan(),bg);number(p,176,224,f.word(8),5,Color::white(),bg);}
            else{text(p,0,208,"t(ms)",Color::yellow(),bg);number(p,48,208,f.word(1),10,Color::yellow(),bg);text(p,144,208,"FLAGS",Color::cyan(),bg);number(p,192,208,f.word(7)>>16,5,Color::white(),bg);text(p,0,224,"EPOCH",Color::cyan(),bg);number(p,48,224,f.word(3),10,Color::white(),bg);}}
        buttons(p,"FILES","INFO","TIME","EXIT");
    }
    void paint_info(Painter& p){heading(p,"INITIAL SCAN / NHJ v3");const auto& i=view_.info();const auto& h=i.header;const auto& c=i.context;
        char f[9],stamp[18];hlog_stamp(stamp,{c.word(0),c.word(1)});label(p,16,"START",stamp,64,Color::yellow());hlog_freq(f,h.word(1));label(p,32,"FROM MHz",f,88,Color::cyan());hlog_freq(f,h.word(2));label(p,48,"TO MHz",f,88,Color::cyan());
        text(p,0,64,"STEP kHz",Color::cyan());number(p,88,64,h.word(3),7);text(p,0,80,"MERGE kHz",Color::cyan());number(p,88,80,h.word(4),5);
        text(p,0,96,"LNA",Color::cyan());number(p,32,96,h.word(6),2);text(p,64,96,"VGA",Color::cyan());number(p,96,96,h.word(7),2);text(p,128,96,"THR",Color::cyan());number(p,160,96,h.word(5),2);
        text(p,0,112,"AMP",Color::cyan());number(p,32,112,h.word(8)&1,1);text(p,64,112,"ATT",Color::cyan());number(p,96,112,h.word(8)>>1&127,3);label(p,128,"BACKGROUND",h.word(8)&256?"ON":"OFF",96);
        text(p,0,144,"FM",Color::cyan());text(p,24,144,c.word(3)&1?"ON":"OFF");text(p,56,144,"GSM",Color::cyan());text(p,88,144,c.word(3)&2?"ON":"OFF");text(p,120,144,"W24",Color::cyan());text(p,152,144,c.word(3)&4?"ON":"OFF");text(p,184,144,"W58",Color::cyan());text(p,216,144,c.word(3)&8?"ON":"OFF");
        label(p,160,"SOUND",c.word(4)==0?"OFF":c.word(4)==1?"BEEP":"TWO-TONE",56);text(p,144,160,"IGN",Color::cyan());number(p,176,160,c.word(6),3);
        for(unsigned j=0;j<3;++j){const int y=176+j*16;char name[]="U1";name[1]=char('1'+j);text(p,0,y,name,Color::cyan());text(p,24,y,c.word(5)&(1u<<j)?"ON":"OFF",Color::white());hlog_freq(f,i.ranges.word(j*2));text(p,56,y,f,Color::cyan());hlog_freq(f,i.ranges.word(j*2+1));text(p,144,y,f,Color::cyan());}
        text(p,0,224,"CHANGES",Color::cyan());number(p,72,224,i.settings_changes,8);text(p,144,224,"STOP",Color::cyan());number(p,184,224,i.footer.word(5),7);buttons(p,"VIEW","CHG","FILES","EXIT");
    }
    void paint_changes(Painter& p){heading(p,"SETTINGS / EPOCH (NO RTC)");text(p,0,16,"EPOCH",Color::cyan());text(p,88,16,"LNA VGA THR",Color::cyan());text(p,184,16,"SEQ",Color::cyan());
        if(!change_count_)text(p,0,32,"NO CHANGES",Color::yellow());
        if(field_==0)rect(p,82,32,2,128,Color::cyan());
        for(unsigned i=0;i<change_count_;++i){const auto& f=changes_[i];const int y=32+i*16;number(p,0,y,f.word(1),10);number(p,88,y,f.word(2),3);number(p,120,y,f.word(3),3);number(p,152,y,f.word(4),3);number(p,184,y,f.word(0),7);}
        text(p,0,160,"CHG",Color::cyan());number(p,32,160,change_count_?change_first_+1:0,10);text(p,112,160,"/",Color::cyan());number(p,120,160,view_.info().settings_changes,10);
        const auto& f=view_.info().footer;text(p,0,176,"FIFO",Color::cyan());number(p,40,176,f.word(2),10);text(p,128,176,"STORE",Color::cyan());number(p,168,176,f.word(3),9);text(p,0,192,"DET",Color::cyan());number(p,40,192,f.word(4),10);text(p,128,192,"STOP",Color::cyan());number(p,168,192,f.word(5),9);text(p,0,208,"DURATION ms",Color::cyan());number(p,104,208,f.word(1),10,Color::yellow());if(error_!=Error::none)error_line(p,224);buttons(p,"INFO","VIEW","FILES","EXIT");
    }
    void paint_confirm(Painter& p){heading(p,"DELETE SELECTED NHJ?");char line[31]{};const size_t n=std::strlen(action_name_);std::memcpy(line,action_name_,n>30?30:n);text(p,0,48,line,Color::yellow());if(n>30)text(p,0,64,action_name_+30,Color::yellow());text(p,0,112,"THIS CANNOT BE UNDONE",Color::red());text(p,0,144,"SELECT CANCEL OR DELETE");
        const auto a=field_==0?Color::white():Color::dark_cyan(),b=field_==1?Color::white():Color::red();rect(p,0,248,118,32,a);rect(p,122,248,118,32,b);text(p,32,256,"CANCEL",field_==0?Color::black():Color::white(),a);text(p,154,256,"DELETE",field_==1?Color::black():Color::white(),b);}
    NavigationView& nav_;HlogSource source_{};HlogViewport<HlogSource> view_{};HlogPreview preview_{};HlogSource::Name files_[HlogSource::list_capacity]{};
    uint32_t file_index_=0,file_first_=0,files_total_=0;unsigned files_used_=0;bool absolute_=false,detail_=false;
    char action_name_[HlogSource::name_capacity]{};std::string rename_text_{};hm::ArchiveFrame changes_[8]{};uint32_t change_first_=0;unsigned change_count_=0;
};
class HlogView final:public View {
public:explicit HlogView(NavigationView& nav):page_(nav){add_children({&page_});page_.begin();}
    static void operator delete(void* p) noexcept{if(p)chHeapFree(p);}
    std::string title()const override{return "n-HLOG F2";}void focus()override{page_.focus();}
private:Page page_;
};
static_assert(sizeof(HlogView)<=14u*1024u,"HLOG heap limit");
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.hlog_budget"))) static const volatile uint32_t hlog_budget[2]={sizeof(HlogView),heap_reserve};
void initialize_app(NavigationView& nav){
    if(free_heap()<hlog_budget[0]+hlog_budget[1]+16){nav.display_modal("HLOG","RAM LOW");return;}
    auto* raw=chHeapAlloc(nullptr,hlog_budget[0]);if(!raw){nav.display_modal("HLOG","RAM ALLOC FAIL");return;}
    if(free_heap()<heap_reserve){chHeapFree(raw);return;}
    auto* view=::new(raw) HlogView(nav);if(free_heap()<heap_reserve){delete view;return;}(void)push_owned(nav,view);
}
}
extern "C" {
__attribute__((section(".external_app.app_neptun_ui_lab.application_information"),used))
application_information_t _application_information_neptun_ui_lab={
(uint8_t*)0,ui::external_app::neptun_ui_lab::initialize_app,CURRENT_HEADER_VERSION,VERSION_MD5,"n-HLOG",
{0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},ui::Color::cyan().v,app_location_t::UTILITIES,-1,{0,0,0,0},0};
}
