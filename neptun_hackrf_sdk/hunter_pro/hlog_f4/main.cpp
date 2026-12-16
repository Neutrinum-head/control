// SPDX-License-Identifier: GPL-2.0-or-later
// HLOG F4: professional archive UI and cooperative read-only universal search.
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_painter.hpp"
#include "ui_navigation.hpp"
#include "ui_textentry.hpp"
#include "ui_alphanum.hpp"
#include "external_app.hpp"
#include "ch.h"
#include "hlog_catalog_adapter.hpp"
#include "hlog_navigation.hpp"
#include "neptun_ui_common.hpp"
#include "hlog_search.hpp"
#include "event_m0.hpp"
#include <cstring>
#include <new>
namespace ui::external_app::neptun_ui_lab {
namespace uc=neptun::ui_common;
namespace pal=uc::dark;
using Mode=catalog::Screen;
static constexpr size_t heap_reserve=2048;
static size_t free_heap(){size_t pool=0;chHeapStatus(nullptr,&pool);return pool+chCoreStatus();}
__attribute__((noinline,noipa)) static View* push_owned(NavigationView& nav,View* view){return nav.push_view(std::unique_ptr<View>(view));}
class Page final:public Widget {
public:
    explicit Page(NavigationView& nav):Widget({0,0,240,280}),nav_(nav){set_focusable(true);}
    void begin(){reload_catalog();}
    void search_tick(){if(mode()==Mode::search_run&&search_.running()){search_.step(source_);if(!search_.running())finish_search_page();else set_dirty();}}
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
        const Mode m=mode();
        if(m==Mode::files&&field_==0)move_file(delta);
        else if(m==Mode::records&&field_==0)move_record(delta);
        else if(m==Mode::records&&field_==1)detail_=!detail_;
        else if(m==Mode::history&&field_==0)move_change(delta);
        else if(m==Mode::search_results&&field_==0)move_result(delta);
        else if(m==Mode::confirm)field_=field_?0:1;
        else if(delta>0)field_=field_==max_field()?0:field_+1;
        else field_=field_?field_-1:max_field();
        set_dirty();return true;
    }
    bool on_touch(TouchEvent t) override{
        const int x=t.point.x()-screen_rect().left(),y=t.point.y()-screen_rect().top();
        const bool inside=x>=0&&x<240&&y>=0&&y<280;
        const Mode m=mode();
        const unsigned action=inside&&y>=248?((m==Mode::confirm||m==Mode::search_run)?unsigned(x>=120):action_start()+unsigned(x)/60):(inside&&m==Mode::record_nav&&y>=208&&y<240?4u:inside&&m==Mode::search&&y>=16&&y<144?unsigned(y-16)/16:UINT32_MAX);
        if(t.type==TouchEvent::Type::End){const bool run=touch_armed_&&m==touch_mode_&&action==touch_field_&&field_==action;touch_armed_=false;if(run)activate();return true;}
        if(t.type==TouchEvent::Type::Move){if(m!=touch_mode_||action!=touch_field_)touch_armed_=false;return true;}
        touch_armed_=false;if(!inside)return false;focus();
        if(action!=UINT32_MAX){field_=action;touch_mode_=m;touch_field_=field_;touch_armed_=true;set_dirty();return true;}
        if(m==Mode::confirm)return true;
        if(!hit_view_&&m==Mode::files&&y<16&&x>=72&&x<120){field_=5;begin_search_editor();}
        else if(!hit_view_&&m==Mode::records&&y<16&&x>=72&&x<120){field_=7;begin_search_editor();}
        else if(m==Mode::search_results&&y>=32&&y<176){const unsigned n=unsigned(y-32)/16;if(n<result_used()){field_=0;result_row_=n;}}
        else if(m==Mode::files&&y>=16&&y<160){const unsigned n=unsigned(y-16)/16;if(n<archive_.page().count()){field_=0;file_row_=n;}}
        else if(m==Mode::records&&y>=0&&y<16&&x>=24&&x<64){enter(Mode::record_nav);}
        else if(m==Mode::records&&y>=32&&y<208){const unsigned n=unsigned(y-32)/16;if(n<view_.count()){field_=0;const int d=int(n)-int(view_.selected().ordinal-view_.first());move_record(d);}}
        else if(m==Mode::records&&y>=208&&y<240){field_=1;detail_=!detail_;}
        set_dirty();return true;
    }
    void paint(Painter& p) override{
        p.fill_rectangle(screen_rect(),Color{pal::background});
        const Mode m=mode();
        if(m==Mode::files)paint_files(p);
        else if(m==Mode::records)paint_records(p);
        else if(m==Mode::info)paint_info(p);
        else if(m==Mode::history)paint_history(p);
        else if(m==Mode::tools)paint_tools(p);
        else if(m==Mode::record_nav)paint_nav(p);
        else if(m==Mode::search)paint_search(p);
        else if(m==Mode::search_run)paint_search_run(p);
        else if(m==Mode::search_results)paint_results(p);
        else paint_confirm(p);
    }
private:
    enum class Error:uint8_t{none,directory,invalid,read,close,rename,remove,ram};
    Mode mode()const{return navigation_.current();}
    unsigned action_start()const{const Mode m=mode();return m==Mode::search?8:m==Mode::records?3:(m==Mode::files||m==Mode::history||m==Mode::search_results?1:0);}
    unsigned max_field()const{return mode()==Mode::confirm||mode()==Mode::search_run?1:mode()==Mode::record_nav?4:mode()==Mode::files&&!hit_view_?5:mode()==Mode::records&&!hit_view_?7:action_start()+3;}
    void enter(Mode m){(void)navigation_.enter(m);field_=0;touch_armed_=false;set_dirty();}
    void back(){if(mode()==Mode::search_run){stop_search();return;}if(mode()==Mode::search_results){search_editor();return;}if(mode()==Mode::search){end_search();return;}if(hit_view_&&navigation_.depth()<=2){back_from_hit();return;}if(!navigation_.back()){nav_.pop();return;}field_=0;touch_armed_=false;if(mode()==Mode::files&&!source_.close())error_=Error::close;set_dirty();}
    void files_after_error(Error e){if(hit_view_){back_from_hit();search_error_=true;return;}error_=e;navigation_.reset();field_=0;if(!source_.close())error_=Error::close;set_dirty();}
    const ArchiveRow* selected_file()const{return file_row_<archive_.page().count()?&archive_.page().row(file_row_):nullptr;}
    void reload_catalog(catalog::Side side=catalog::Side::all,const catalog::CatalogKey* anchor=nullptr,bool last=false){
        navigation_.reset();field_=0;file_row_=0;error_=Error::none;
        if(!archive_.load(source_,sort_,side,anchor)){error_=archive_.close_failed()?Error::close:Error::directory;set_dirty();return;}
        if(last&&archive_.page().count())file_row_=archive_.page().count()-1;
        set_dirty();
    }
    void move_file(int32_t d){
        while(d&&archive_.page().count()){
            if(d>0){
                if(file_row_+1<archive_.page().count())++file_row_;
                else if(archive_.page().first()+archive_.page().count()<archive_.page().total()){
                    const auto key=archive_.page().row(file_row_).key;reload_catalog(catalog::Side::after,&key);
                }else break;
                --d;
            }else{
                if(file_row_)--file_row_;
                else if(archive_.page().first()){
                    const auto key=archive_.page().row(0).key;reload_catalog(catalog::Side::before,&key,true);
                }else break;
                ++d;
            }
        }
    }
    void toggle_sort(){
        sort_=sort_==catalog::Sort::newest?catalog::Sort::oldest:catalog::Sort::newest;
        // Explicitly changing sort begins at the first row of the new order.
        reload_catalog();
    }
    void open_log(){const auto* row=selected_file();if(!row)return;error_=Error::none;
        if(!source_.open(row->key.name)||!view_.open(source_)){files_after_error(Error::invalid);return;}
        std::strcpy(active_name_,row->key.name);detail_=false;absolute_=false;change_first_=0;change_count_=0;enter(Mode::info);
    }
    void move_record(int32_t delta){if(!view_.move(source_,delta))files_after_error(Error::read);}
    void record_nav(unsigned action){
        bool ok=true;
        if(action==0)ok=view_.jump_edge(source_,false);
        else if(action==1)ok=view_.move(source_,-int32_t(HlogViewport<HlogSource>::capacity));
        else if(action==2)ok=view_.move(source_,int32_t(HlogViewport<HlogSource>::capacity));
        else ok=view_.jump_edge(source_,true);
        if(ok)back();else files_after_error(Error::read);
    }
    void begin_rename(){const auto* row=selected_file();if(!row)return;const char* name=row->key.name;
        if(!source_.close()){error_=Error::close;set_dirty();return;}
        if(free_heap()<heap_reserve+sizeof(AlphanumView)+1024){error_=Error::ram;set_dirty();return;}
        std::strcpy(action_name_,name);rename_text_.assign(name+7,std::strlen(name)-11);
        text_prompt(nav_,rename_text_,HlogSource::name_capacity-12,ENTER_KEYBOARD_MODE_ALPHA,
            [this](std::string& stem){rename_done(stem);});
    }
    void rename_done(const std::string& stem){
        char name[HlogSource::name_capacity]{};const size_t n=stem.size();
        if(!n||n>sizeof(name)-12){error_=Error::rename;set_dirty();return;}
        std::memcpy(name,"HUNTER_",7);std::memcpy(name+7,stem.data(),n);std::memcpy(name+7+n,".nhj",5);
        if(std::strlen(name)!=n+11||!source_.rename_log(action_name_,name)){error_=Error::rename;set_dirty();return;}
        catalog::CatalogKey key{};if(!archive_.key_for(source_,name,key)){files_after_error(Error::close);return;}
        reload_catalog(catalog::Side::at_or_after,&key);
    }
    void begin_delete(){const auto* row=selected_file();if(!row)return;std::strcpy(action_name_,row->key.name);delete_key_=row->key;delete_preview_=row->preview;enter(Mode::confirm);}
    void confirm_delete(){const bool yes=field_==1;back();if(!yes)return;
        if(!source_.delete_log(action_name_)){error_=Error::remove;set_dirty();return;}
        reload_catalog(catalog::Side::at_or_after,&delete_key_);
        if(!archive_.page().count()&&archive_.page().total())reload_catalog();
    }
    void activate(){
        const Mode m=mode();
        if(m==Mode::search){if(field_<8)edit_search(field_);else if(field_==8)end_search();else if(field_==9)reset_search();else if(field_==10){file_results_=true;start_search_page(0,0,0);}else nav_.pop();return;}
        if(m==Mode::search_run){if(field_==0)stop_search();else{search_.stop(source_);nav_.pop();}return;}
        if(m==Mode::search_results){if(field_==0||field_==3)open_result();else if(field_==1)search_editor();else if(field_==2){file_results_=!file_results_;result_row_=0;set_dirty();}else nav_.pop();return;}
        if(!hit_view_&&((m==Mode::files&&field_==5)||(m==Mode::records&&field_==7))){begin_search_editor();return;}
        if(m==Mode::confirm){confirm_delete();return;}
        if(m==Mode::files){if(field_<=1)open_log();else if(field_==2)toggle_sort();else if(field_==3)enter(Mode::tools);else nav_.pop();return;}
        if(m==Mode::tools){if(field_==0)back();else if(field_==1)begin_rename();else if(field_==2)begin_delete();else nav_.pop();return;}
        if(m==Mode::record_nav){if(field_==4)back();else record_nav(field_);return;}
        if(m==Mode::records){if(field_<=1)detail_=!detail_;else if(field_==2)enter(Mode::record_nav);else if(field_==3)back();else if(field_==4)enter(Mode::info);else if(field_==5)absolute_=!absolute_;else nav_.pop();}
        else if(m==Mode::info){if(field_==0)back();else if(field_==1)enter(Mode::records);else if(field_==2){enter(Mode::history);load_changes(change_first_);}else nav_.pop();}
        else if(m==Mode::history){if(field_==0)move_change(1);else if(field_==1)back();else if(field_==2)enter(Mode::info);else if(field_==3)enter(Mode::records);else nav_.pop();}
        set_dirty();
    }
    void load_changes(uint32_t first){error_=Error::none;change_count_=0;change_first_=first;uint32_t seen=0;hm::ArchiveFrame f{};
        for(uint32_t i=3;i<view_.info().frames-1;++i){if(!source_.read_at(i,f)){error_=Error::read;break;}if((hm::ArchiveEntry::get(f.bytes)&255)!=hm::ArchiveFrame::live_settings)continue;
            if(!f.valid(hm::ArchiveFrame::live_settings,i)){error_=Error::read;break;}
            if(seen++<first)continue;
            changes_[change_count_++]=f;if(change_count_==8)break;}
    }
    void move_change(int32_t d){const uint32_t total=view_.info().settings_changes;if(!total)return;const int64_t n=int64_t(change_first_)+d;const uint32_t dest=n<0?0:(n>=total?total-1:uint32_t(n));if(dest!=change_first_)load_changes(dest);}
    void rect(Painter& p,int x,int y,int w,int h,uint16_t c){const auto r=screen_rect();p.fill_rectangle({Coord(r.left()+x),Coord(r.top()+y),Coord(w),Coord(h)},Color{c});}
    void text(Painter& p,int x,int y,const char* s,uint16_t c=pal::primary,uint16_t bg=pal::background){
        const auto r=screen_rect();if(x<0||x>=240||y<0||y>264)return;
        const size_t n=std::strlen(s),max=unsigned(240-x)/8;p.draw_string({Coord(r.left()+x),Coord(r.top()+y)},style().font,Color{c},Color{bg},std::string_view(s,n<max?n:max));}
    void number(Painter& p,int x,int y,uint32_t v,unsigned width,uint16_t c=pal::primary,uint16_t bg=pal::background){char s[12];hlog_unsigned(s,width,v);s[width]=0;text(p,x,y,s,c,bg);}
    void button(Painter& p,unsigned i,const char* label){const bool active=field_==action_start()+i;const auto ink=uc::button(active);rect(p,i*60+1,248,58,32,ink.bg);if(active)rect(p,i*60+1,248,58,2,pal::accent);text(p,i*60+(60-int(std::strlen(label))*8)/2,256,label,ink.fg,ink.bg);}
    void buttons(Painter& p,const char* a,const char* b,const char* c,const char* d){button(p,0,a);button(p,1,b);button(p,2,c);button(p,3,d);}
    void heading(Painter& p,const char* label){rect(p,0,0,240,16,pal::panel);text(p,0,0,label,pal::accent,pal::panel);}
    void count(Painter& p,uint32_t current,uint32_t total){char s[22];const unsigned n=uc::counter(s,current,total);text(p,240-int(n*8),0,s,pal::primary,pal::panel);}
    void group(Painter& p,int y,const char* label){rect(p,0,y,240,16,pal::panel);text(p,0,y,label,pal::accent,pal::panel);}
    void label(Painter& p,int y,const char* key,const char* val,int x=64,uint16_t c=pal::primary){text(p,0,y,key,pal::muted);text(p,x,y,val,c);}
    void duration_line(Painter& p,int y,const char* key,uint32_t ms){char s[15];uc::duration(s,ms);label(p,y,key,s,104,pal::time);}
    void error_line(Painter& p,int y){const char* s="";if(error_==Error::directory)s="DIRECTORY ERROR";else if(error_==Error::invalid)s="INVALID / INCOMPLETE NHJ";else if(error_==Error::read)s="READ / CRC ERROR";else if(error_==Error::close)s="CLOSE ERROR";else if(error_==Error::rename)s="RENAME FAILED / EXISTS";else if(error_==Error::remove)s="DELETE FAILED";else if(error_==Error::ram)s="RAM LOW: KEYBOARD";text(p,0,y,s,pal::danger);}
    void preview_lines(Painter& p,const HlogPreview& v,int y){if(!v.valid){text(p,0,y,"NO VALID SUMMARY",pal::warning);return;}char t[18];hlog_stamp(t,v.start);label(p,y,"START",t,64,pal::time);hlog_stamp(t,v.end);label(p,y+16,"~END",t,64,pal::time);text(p,0,y+32,"RECORDS",pal::muted);number(p,72,y+32,v.observations,10);duration_line(p,y+48,"DURATION",v.duration);}
    void file_leaf(Painter& p,int y,const ArchiveRow& row,bool sel){const auto ink=uc::row(sel);rect(p,0,y,232,16,ink.bg);if(sel&&field_==0)rect(p,0,y,2,16,pal::accent);
        const char* stem=row.key.name+7;const size_t n=std::strlen(stem)-4;char leaf[29]{};
        // Only canonical filenames matching the validated session date become a human-readable date.
        if(n==18&&stem[8]=='_'&&stem[15]=='_'&&row.key.rtc){char canonical[16];uc::fixed_digits(canonical,8,row.key.date);canonical[8]='_';uc::fixed_digits(canonical+9,6,row.key.time);canonical[15]=0;
            if(!std::memcmp(stem,canonical,15)&&stem[16]>='0'&&stem[16]<='9'&&stem[17]>='0'&&stem[17]<='9'){
                char date[18];hlog_stamp(date,row.preview.start);std::memcpy(leaf,date,17);leaf[17]=' ';leaf[18]='#';leaf[19]=stem[16];leaf[20]=stem[17];leaf[21]=0;text(p,8,y,leaf,ink.fg,ink.bg);return;}}
        const unsigned keep=n>27?26:unsigned(n);std::memcpy(leaf,stem,keep);if(n>27)leaf[26]='~';text(p,8,y,leaf,ink.fg,ink.bg);
    }
    void paint_files(Painter& p){const auto& page=archive_.page();heading(p,"ARCHIVE");{const auto ink=uc::button(field_==5);rect(p,72,0,48,16,ink.bg);text(p,80,0,"FIND",ink.fg,ink.bg);}count(p,page.count()?page.first()+file_row_+1:0,page.total());
        for(unsigned i=0;i<page.count();++i)file_leaf(p,16+int(i)*16,page.row(i),i==file_row_);
        if(page.total()>page.count()){const auto thumb=uc::scroll_thumb(page.first(),page.count(),page.total(),144);rect(p,236,16,4,144,pal::panel);rect(p,236,16+int(thumb.offset),4,int(thumb.length),pal::muted);}
        rect(p,0,160,240,1,pal::divider);text(p,0,160,"PREVIEW - UNVERIFIED",pal::warning);text(p,216,160,sort_==catalog::Sort::newest?"NEW":"OLD",pal::muted);
        const auto* row=selected_file();if(row)preview_lines(p,row->preview,176);else text(p,0,176,"NO NHJ FILES",pal::muted);
        if(error_!=Error::none){rect(p,0,224,240,16,pal::background);error_line(p,224);}buttons(p,"OPEN","SORT","TOOLS","EXIT");
    }
    HlogStamp observation_stamp(uint32_t ms)const{const auto& i=view_.info();if(!i.has_origin)return {};HlogStamp origin{i.origin.word(0),i.origin.word(1)};if(!stamp_valid(origin))return {};return stamp_add(origin,ms/1000);}
    void paint_records(Painter& p){heading(p,"REC NAV");if(!hit_view_){const auto ink=uc::button(field_==7);rect(p,72,0,48,16,ink.bg);text(p,80,0,"FIND",ink.fg,ink.bg);}if(field_==2){rect(p,24,0,32,16,pal::selection);text(p,32,0,"NAV",pal::primary,pal::selection);}count(p,view_.selected().ordinal,view_.info().observations);
        text(p,0,16,absolute_?"~TIME":"t(s)",pal::muted);text(p,80,16,"MHz",pal::muted);text(p,144,16,"dBFS",pal::muted);text(p,192,16,"BW kHz",pal::muted);
        if(!view_.count())text(p,0,32,"NO OBSERVATIONS",pal::warning);
        for(unsigned j=0;j<view_.count();++j){const auto& row=view_.row(j);const auto& f=row.frame;const int y=32+j*16;const bool sel=row.ordinal==view_.selected().ordinal;const auto ink=uc::row(sel);rect(p,0,y,240,16,ink.bg);
            char t[10],freq[9],db[7];if(absolute_){char s[18];hlog_stamp(s,observation_stamp(f.word(1)));t[0]='~';std::memcpy(t+1,s+9,8);t[9]=0;}else hlog_time(t,f.word(1));
            hlog_freq(freq,f.word(0));hlog_db(db,hm::ArchiveEntry::signed32(f.word(5)));text(p,0,y,t,uc::row(sel,pal::time).fg,ink.bg);text(p,80,y,freq,uc::row(sel,pal::accent).fg,ink.bg);text(p,144,y,db,uc::row(sel,pal::primary).fg,ink.bg);if(f.word(2))number(p,200,y,f.word(2),5,ink.fg,ink.bg);else text(p,216,y,"---",ink.fg,ink.bg);}
        if(view_.selected().ordinal){const auto& f=view_.selected().frame;const auto ink=uc::row(field_==1);rect(p,0,208,240,32,ink.bg);const uint16_t label_color=field_==1?pal::primary:pal::muted;
            if(!detail_){char db[7];hlog_db(db,hm::ArchiveEntry::signed32(f.word(6)));text(p,0,208,"BG",label_color,ink.bg);text(p,24,208,db,ink.fg,ink.bg);text(p,80,208,"D",label_color,ink.bg);const int64_t d=int64_t(hm::ArchiveEntry::signed32(f.word(5)))-hm::ArchiveEntry::signed32(f.word(6));hlog_db(db,d>INT32_MAX?INT32_MAX:(d<INT32_MIN?INT32_MIN:int32_t(d)));text(p,96,208,db,ink.fg,ink.bg);text(p,152,208,"BIN",label_color,ink.bg);number(p,176,208,f.word(7)&65535,5,ink.fg,ink.bg);text(p,0,224,"FRAME",label_color,ink.bg);number(p,40,224,f.word(4),10,ink.fg,ink.bg);text(p,128,224,"MERGE",label_color,ink.bg);number(p,176,224,f.word(8),5,ink.fg,ink.bg);}
            else{text(p,0,208,"t(ms)",label_color,ink.bg);number(p,48,208,f.word(1),10,ink.fg,ink.bg);text(p,144,208,"FLAGS",label_color,ink.bg);number(p,192,208,f.word(7)>>16,5,ink.fg,ink.bg);text(p,0,224,"EPOCH",label_color,ink.bg);number(p,48,224,f.word(3),10,ink.fg,ink.bg);}}
        const auto thumb=uc::scroll_thumb(view_.first()?view_.first()-1:0,view_.count(),view_.info().observations,240);rect(p,0,241,240,3,pal::panel);if(thumb.length)rect(p,int(thumb.offset),241,int(thumb.length),3,pal::accent);
        buttons(p,"BACK","INFO","TIME","EXIT");
    }
    void paint_info(Painter& p){heading(p,"SCAN INFO / NHJ v3");const auto& i=view_.info();const auto& h=i.header;const auto& c=i.context;
        char f[9],stamp[18];hlog_stamp(stamp,{c.word(0),c.word(1)});label(p,16,"START",stamp,64,pal::time);group(p,32,"FREQUENCY / MHz");hlog_freq(f,h.word(1));text(p,0,48,f,pal::accent);text(p,80,48,"TO",pal::muted);hlog_freq(f,h.word(2));text(p,112,48,f,pal::accent);
        text(p,0,64,"STEP kHz",pal::muted);number(p,64,64,h.word(3),7);text(p,128,64,"MRG kHz",pal::muted);number(p,184,64,h.word(4),7);
        group(p,80,"RF SETTINGS / dB");text(p,0,96,"LNA",pal::muted);number(p,32,96,h.word(6),2);text(p,64,96,"VGA",pal::muted);number(p,96,96,h.word(7),2);text(p,128,96,"THR",pal::muted);number(p,160,96,h.word(5),2);
        text(p,0,112,"AMP",pal::muted);text(p,32,112,h.word(8)&1?"ON":"OFF");text(p,64,112,"ATT",pal::muted);number(p,96,112,h.word(8)>>1&127,3);text(p,136,112,"BG",pal::muted);text(p,168,112,h.word(8)&256?"ON":"OFF");
        group(p,128,"CONFIG / U1-U3 MHz");text(p,0,144,"FM",pal::muted);text(p,24,144,c.word(3)&1?"ON":"OFF",c.word(3)&1?pal::primary:pal::muted);text(p,56,144,"GSM",pal::muted);text(p,88,144,c.word(3)&2?"ON":"OFF",c.word(3)&2?pal::primary:pal::muted);text(p,120,144,"W24",pal::muted);text(p,152,144,c.word(3)&4?"ON":"OFF",c.word(3)&4?pal::primary:pal::muted);text(p,184,144,"W58",pal::muted);text(p,216,144,c.word(3)&8?"ON":"OFF",c.word(3)&8?pal::primary:pal::muted);
        label(p,160,"SOUND",c.word(4)==0?"OFF":c.word(4)==1?"BEEP":"TWO-TONE",56);text(p,144,160,"IGN",pal::muted);number(p,176,160,c.word(6),3);
        for(unsigned j=0;j<3;++j){const int y=176+j*16;char name[]="U1";name[1]=char('1'+j);const bool on=c.word(5)&(1u<<j);text(p,0,y,name,pal::muted);text(p,24,y,on?"ON":"OFF",on?pal::primary:pal::muted);hlog_freq(f,i.ranges.word(j*2));text(p,56,y,f,on?pal::accent:pal::muted);hlog_freq(f,i.ranges.word(j*2+1));text(p,144,y,f,on?pal::accent:pal::muted);}
        text(p,0,224,"CHANGES",pal::muted);number(p,72,224,i.settings_changes,8);text(p,144,224,"STOP",pal::muted);number(p,184,224,i.footer.word(5),7);buttons(p,"BACK","VIEW","CHG","EXIT");
    }
    void paint_history(Painter& p){heading(p,"SETTINGS HISTORY");const auto& f=view_.info().footer;
        if(!change_count_){text(p,0,32,error_==Error::none?"NO SETTINGS CHANGES":"HISTORY READ FAILED",error_==Error::none?pal::muted:pal::danger);group(p,64,"SESSION SUMMARY");duration_line(p,80,"DURATION",f.word(1));text(p,0,96,"RECORDS",pal::muted);number(p,72,96,view_.info().observations,10);}
        else{text(p,0,16,"EPOCH",pal::muted);text(p,88,16,"LNA VGA THR",pal::muted);text(p,184,16,"SEQ",pal::muted);
            for(unsigned i=0;i<change_count_;++i){const auto& a=changes_[i];const int y=32+i*16;number(p,0,y,a.word(1),10);number(p,88,y,a.word(2),3);number(p,120,y,a.word(3),3);number(p,152,y,a.word(4),3);number(p,184,y,a.word(0),7);}}
        text(p,0,160,"CHG",pal::muted);char c[22];uc::counter(c,change_count_?change_first_+1:0,view_.info().settings_changes);text(p,40,160,c);text(p,0,176,"FIFO",pal::muted);number(p,40,176,f.word(2),10);text(p,128,176,"STORE",pal::muted);number(p,168,176,f.word(3),9);text(p,0,192,"DET",pal::muted);number(p,40,192,f.word(4),10);text(p,128,192,"STOP",pal::muted);number(p,168,192,f.word(5),9);if(change_count_)duration_line(p,208,"DURATION",f.word(1));if(error_!=Error::none)error_line(p,224);else text(p,0,224,"EPOCH ONLY / NO RTC",pal::muted);buttons(p,"BACK","INFO","VIEW","EXIT");
    }
    void full_name(Painter& p,int y,const char* name){char line[31]{};const size_t n=std::strlen(name);std::memcpy(line,name,n>30?30:n);text(p,0,y,line,pal::time);if(n>30)text(p,0,y+16,name+30,pal::time);}
    void paint_tools(Painter& p){heading(p,"FILE TOOLS");const auto* row=selected_file();if(row){full_name(p,32,row->key.name);text(p,0,64,"PREVIEW - UNVERIFIED",pal::warning);preview_lines(p,row->preview,80);}else text(p,0,32,"NO NHJ SELECTED",pal::muted);if(error_!=Error::none)error_line(p,224);buttons(p,"BACK","REN","DEL","EXIT");}
    void paint_confirm(Painter& p){heading(p,"DELETE SELECTED NHJ?");full_name(p,32,action_name_);text(p,0,64,"PREVIEW - UNVERIFIED",pal::warning);preview_lines(p,delete_preview_,80);text(p,0,176,"THIS CANNOT BE UNDONE",pal::danger);text(p,0,208,"CANCEL IS DEFAULT",pal::muted);
        const auto a=uc::button(field_==0),b=uc::button(field_==1,true);rect(p,0,248,118,32,a.bg);rect(p,122,248,118,32,b.bg);if(field_==0)rect(p,0,248,118,2,pal::accent);else rect(p,122,248,118,2,pal::danger);text(p,32,256,"CANCEL",a.fg,a.bg);text(p,154,256,"DELETE",b.fg,b.bg);}
    void paint_nav(Painter& p){heading(p,"RECORD NAVIGATION");text(p,0,32,"FIRST: START OF LOG",pal::primary);text(p,0,64,"-PAGE: 11 RECORDS BACK",pal::primary);text(p,0,96,"+PAGE: 11 RECORDS NEXT",pal::primary);text(p,0,128,"LAST: END OF LOG",pal::primary);text(p,0,176,"BACK KEY: CANCEL",pal::muted);text(p,0,192,"BG: dBFS / D: delta dB",pal::muted);const auto ink=uc::button(field_==4);rect(p,1,208,238,32,ink.bg);if(field_==4)rect(p,1,208,238,2,pal::accent);text(p,104,216,"BACK",ink.fg,ink.bg);buttons(p,"FIRST","-PAGE","+PAGE","LAST");}
    // Search is an overlay on the F3 navigation stack. Leaving restores the
    // original file and observation, not a stale open FIL or cursor.
    void begin_search_editor(){
        if(hit_view_)return;
        saved_nav_=navigation_;saved_ordinal_=mode()==Mode::records?view_.selected().ordinal:0;saved_record_=mode()==Mode::records;
        saved_absolute_=absolute_;saved_detail_=detail_;search_single_[0]=0;
        if(saved_record_)std::strcpy(search_single_,active_name_);else if(const auto* row=selected_file())std::strcpy(search_single_,row->key.name);
        query_.scope=saved_record_?sr::Scope::file:sr::Scope::all;search_error_=false;enter(Mode::search);
    }
    void search_editor(){navigation_=saved_nav_;enter(Mode::search);search_error_=false;}
    void end_search(){
        search_.stop(source_);const bool f=source_.close(),d=source_.scan_close();navigation_=saved_nav_;field_=0;touch_armed_=false;
        if(!f||!d){files_after_error(Error::close);return;}
        if(saved_record_){if(!source_.open(search_single_)||!view_.open(source_,saved_ordinal_)){files_after_error(Error::invalid);return;}std::strcpy(active_name_,search_single_);absolute_=saved_absolute_;detail_=saved_detail_;}
        set_dirty();
    }
    bool parse_search(unsigned row,const std::string& s){
        if(s.size()>=sizeof filter_text_[0]||s.size()!=std::strlen(s.c_str()))return false;
        const char* v=s.c_str();bool ok=false;
        if(row==1)ok=sr::pair(v,3,0,7100000,query_.freq);
        else if(row==2)ok=sr::pair(v,1,INT32_MIN,INT32_MAX,query_.level);
        else if(row==3)ok=sr::pair(v,0,1,UINT32_MAX,query_.width);
        else if(row==4)ok=sr::pair(v,1,INT32_MIN,INT32_MAX,query_.delta);
        else if(row==5)ok=sr::rtc_pair(v,query_.rtc);
        else if(row==6)ok=sr::pair(v,3,0,UINT32_MAX,query_.elapsed);
        else if(row==7){ok=sr::name_valid(v);if(ok)std::strcpy(query_.name,v);}
        if(ok)std::strcpy(filter_text_[row-1],v);
        return ok;
    }
    void edit_search(unsigned row){
        if(!row){if(query_.scope==sr::Scope::all)query_.scope=search_single_[0]?sr::Scope::file:sr::Scope::period;else if(query_.scope==sr::Scope::file)query_.scope=sr::Scope::period;else query_.scope=sr::Scope::all;search_error_=false;set_dirty();return;}
        if(free_heap()<heap_reserve+sizeof(AlphanumView)+1024){search_error_=true;set_dirty();return;}
        search_text_.assign(filter_text_[row-1]);edit_row_=row;
        text_prompt(nav_,search_text_,sizeof filter_text_[0]-1,ENTER_KEYBOARD_MODE_ALPHA,[this](std::string& s){search_error_=!parse_search(edit_row_,s);set_dirty();});
    }
    void reset_search(){const auto scope=query_.scope;query_={};query_.scope=scope;std::memset(filter_text_,0,sizeof filter_text_);search_error_=false;set_dirty();}
    void start_search_page(uint64_t r,uint64_t f,unsigned desired){
        if(!query_.valid()||(mode()==Mode::search&&search_error_)){search_error_=true;set_dirty();return;}
        search_error_=false;result_row_=desired;
        if(!search_.begin(source_,query_,search_single_,r,f)){enter(Mode::search_results);result_row_=0;return;}
        enter(Mode::search_run);
    }
    unsigned result_used()const{return file_results_?search_.pages().file_used():search_.pages().record_used();}
    uint64_t result_first()const{return file_results_?search_.pages().file_first():search_.pages().record_first();}
    uint64_t result_total()const{return file_results_?search_.pages().files():search_.pages().records();}
    void finish_search_page(){enter(Mode::search_results);const auto n=result_used();if(!n)result_row_=0;else if(result_row_>=n)result_row_=n-1;}
    void stop_search(){search_.stop(source_);finish_search_page();}
    void move_result(int32_t d){
        const unsigned used=result_used();if(!used||!d)return;
        const int64_t next=int64_t(result_row_)+d;
        if(next>=0&&next<used){result_row_=unsigned(next);return;}
        const uint64_t first=result_first(),total=result_total();uint64_t dest=first;unsigned desired=0;
        if(d>0){if(total-first<=used){result_row_=used-1;return;}dest=first+used;}
        else{if(!first){result_row_=0;return;}dest=first>sr::Pages::capacity?first-sr::Pages::capacity:0;desired=unsigned(first-dest-1);}
        start_search_page(file_results_?search_.pages().record_first():dest,file_results_?dest:search_.pages().file_first(),desired);
    }
    const sr::Hit* selected_hit()const{if(result_row_>=result_used())return nullptr;return file_results_?&search_.pages().file(result_row_).first:&search_.pages().record(result_row_);}
    void open_result(){
        const auto* ptr=selected_hit();if(!ptr)return;const sr::Hit hit=*ptr;search_error_=false;
        if(!source_.open(hit.name)||!view_.open(source_,hit.ordinal)||(hit.ordinal&&(view_.selected().ordinal!=hit.ordinal||view_.selected().physical!=hit.physical||std::memcmp(view_.selected().frame.bytes,hit.frame,48)))){
            (void)source_.close();search_error_=true;set_dirty();return;
        }
        std::strcpy(active_name_,hit.name);hit_return_nav_=navigation_;hit_view_=true;absolute_=false;detail_=false;change_first_=0;change_count_=0;error_=Error::none;navigation_.reset();enter(hit.ordinal?Mode::records:Mode::info);
    }
    void back_from_hit(){hit_view_=false;navigation_=hit_return_nav_;field_=0;touch_armed_=false;if(!source_.close())search_error_=true;set_dirty();}
    const char* search_label(unsigned i)const{if(i==0)return "SCOPE";if(i==1)return "FREQ MHz";if(i==2)return "LEVEL dBFS";if(i==3)return "BW kHz";if(i==4)return "DELTA dB";if(i==5)return "~RTC";if(i==6)return "t(s)";return "FILE NAME";}
    const char* scope_label()const{return query_.scope==sr::Scope::all?"ALL FILES":query_.scope==sr::Scope::file?"THIS FILE":"PERIOD";}
    void search_value(Painter& p,int y,const char* s){char line[31]{};const size_t n=std::strlen(s);std::memcpy(line,s,n>30?30:n);text(p,0,y,line,pal::time);if(n>30)text(p,0,y+16,s+30,pal::time);}
    void paint_search(Painter& p){
        heading(p,"ARCHIVE SEARCH");
        for(unsigned i=0;i<8;++i){const auto ink=uc::row(field_==i);const int y=16+int(i)*16;rect(p,0,y,240,16,ink.bg);text(p,0,y,search_label(i),uc::row(field_==i,pal::muted).fg,ink.bg);
            const char* v=i?filter_text_[i-1]:scope_label();text(p,96,y,*v?v:"OFF",ink.fg,ink.bg);}
        group(p,144,"INCLUSIVE FILTERS / AND");
        if(field_==5){text(p,0,160,"YYYYMMDDhhmmss,YYYYMMDDhhmmss",pal::muted);text(p,0,176,"UNKNOWN RTC EXCLUDED",pal::muted);}
        else if(field_==7){text(p,0,160,"NAME CONTAINS / IGNORE CASE",pal::muted);text(p,0,176,"EMPTY = ANY NAME",pal::muted);}
        else{text(p,0,160,"MIN,MAX   EMPTY = OFF",pal::muted);text(p,0,176,"USE DECIMAL POINT AND COMMA",pal::muted);}
        if(field_>0&&field_<8)search_value(p,192,filter_text_[field_-1]);else if(query_.scope==sr::Scope::file)search_value(p,192,search_single_);
        if(search_error_)text(p,0,224,"CHECK INPUT / PERIOD / RAM",pal::danger);else if(query_.scope==sr::Scope::period&&!query_.rtc.enabled)text(p,0,224,"PERIOD REQUIRES RTC RANGE",pal::warning);else text(p,0,224,"EMPTY FILTERS = ALL RECORDS",pal::muted);
        buttons(p,"BACK","RESET","START","EXIT");
    }
    void wide_number(Painter& p,int x,int y,uint64_t v,uint16_t color=pal::primary){char b[21];unsigned i=20;b[i]=0;do{b[--i]=char('0'+v%10u);v/=10u;}while(v);text(p,x,y,b+i,color);}
    void paint_search_run(Painter& p){heading(p,"SEARCHING / READ ONLY");full_name(p,24,search_.current_name());text(p,0,64,"FILES VISITED",pal::muted);wide_number(p,120,64,search_.visited());text(p,0,80,"VALID FILES",pal::muted);wide_number(p,120,80,search_.valid());text(p,0,96,"BAD FILES",pal::muted);wide_number(p,120,96,search_.bad(),pal::warning);text(p,0,112,"NAME SKIPPED",pal::muted);wide_number(p,120,112,search_.skipped());text(p,0,128,"FRAMES READ",pal::muted);wide_number(p,120,128,search_.scanned());text(p,0,144,"MATCHED FILES",pal::muted);wide_number(p,120,144,search_.pages().files());text(p,0,160,"MATCHED REC",pal::muted);wide_number(p,120,160,search_.pages().records());
        const auto n=search_.frames();if(n){const unsigned w=unsigned(uint64_t(search_.index())*240/n);rect(p,0,184,240,5,pal::panel);if(w)rect(p,0,184,int(w),5,pal::accent);}text(p,0,208,"ONLY COMPLETED FILES COUNT",pal::muted);text(p,0,224,"STOP RETAINS VERIFIED RESULTS",pal::muted);
        const auto a=uc::button(field_==0),b=uc::button(field_==1);rect(p,1,248,118,32,a.bg);rect(p,121,248,118,32,b.bg);text(p,44,256,"STOP",a.fg,a.bg);text(p,164,256,"EXIT",b.fg,b.bg);}
    void paint_results(Painter& p){
        heading(p,file_results_?"FOUND FILES":"FOUND RECORDS");if(result_total()<=999999u)count(p,result_used()?uint32_t(result_first()+result_row_+1):0,uint32_t(result_total()));
        if(file_results_){text(p,0,16,"FILE NAME",pal::muted);text(p,176,16,"MATCHES",pal::muted);}else{text(p,0,16,"t(s)",pal::muted);text(p,80,16,"MHz",pal::muted);text(p,144,16,"dBFS",pal::muted);text(p,200,16,"BW k",pal::muted);}
        for(unsigned i=0;i<result_used();++i){const int y=32+int(i)*16;const auto ink=uc::row(i==result_row_);rect(p,0,y,240,16,ink.bg);
            if(file_results_){const auto& f=search_.pages().file(i);char leaf[21]{};const char* stem=f.first.name+7;const size_t n=std::strlen(stem)-4;std::memcpy(leaf,stem,n>19?19:n);if(n>19)leaf[19]='~';text(p,0,y,leaf,ink.fg,ink.bg);number(p,160,y,f.matches,10,ink.fg,ink.bg);}
            else{const auto& h=search_.pages().record(i);hm::ArchiveFrame f{};std::memcpy(f.bytes,h.frame,48);char freq[9],db[7],t[10];hlog_freq(freq,f.word(0));hlog_db(db,hm::ArchiveEntry::signed32(f.word(5)));hlog_time(t,f.word(1));text(p,0,y,t,uc::row(i==result_row_,pal::time).fg,ink.bg);text(p,80,y,freq,uc::row(i==result_row_,pal::accent).fg,ink.bg);text(p,144,y,db,ink.fg,ink.bg);if(f.word(2))number(p,200,y,f.word(2),5,ink.fg,ink.bg);else text(p,216,y,"---",ink.fg,ink.bg);}}
        if(const auto* h=selected_hit())full_name(p,176,h->name);else text(p,0,176,"NO MATCHES ON PAGE",pal::warning);
        text(p,0,208,"MATCHES",pal::muted);wide_number(p,64,208,result_total());text(p,0,224,search_error_?"RESULT STALE / READ ERROR":search_.state()==ArchiveSearch::State::stopped?"PARTIAL / STOPPED":search_.state()==ArchiveSearch::State::error?"PARTIAL / IO ERROR":search_.bad()?"DONE / SOME FILES INVALID":"DONE / ENCODER: PAGE",search_error_?pal::danger:pal::muted);
        buttons(p,"BACK",file_results_?"RECS":"FILES","OPEN","EXIT");
    }
    NavigationView& nav_;HlogSource source_{};HlogViewport<HlogSource> view_{};ArchiveCatalog archive_{};catalog::Navigation navigation_{};
    catalog::Sort sort_=catalog::Sort::newest;unsigned file_row_=0,field_=0,touch_field_=0;Mode touch_mode_=Mode::files;Error error_=Error::none;bool absolute_=false,detail_=false,touch_armed_=false;
    char action_name_[HlogSource::name_capacity]{};catalog::CatalogKey delete_key_{};HlogPreview delete_preview_{};std::string rename_text_{};hm::ArchiveFrame changes_[8]{};uint32_t change_first_=0;unsigned change_count_=0;
    ArchiveSearch search_{};sr::Query query_{};catalog::Navigation saved_nav_{},hit_return_nav_{};
    char active_name_[48]{},search_single_[48]{},filter_text_[7][36]{};std::string search_text_{};
    unsigned edit_row_=0,result_row_=0;uint32_t saved_ordinal_=0;bool saved_record_=false,saved_absolute_=false,saved_detail_=false,hit_view_=false,file_results_=true,search_error_=false;
    // The frame callback is destroyed before all state it references.
    MessageHandlerRegistration search_handler_{Message::ID::DisplayFrameSync,[this](Message*){search_tick();}};
};
class HlogView final:public View {
public:explicit HlogView(NavigationView& nav):page_(nav){add_children({&page_});page_.begin();}
    static void operator delete(void* p) noexcept{if(p)chHeapFree(p);}
    std::string title()const override{return "n-HLOG F4";}void focus()override{page_.focus();}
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
