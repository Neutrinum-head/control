// SPDX-License-Identifier: GPL-2.0-or-later
// FAC-02.1: shared file lists and cursor-bound detail bands.
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_painter.hpp"
#include "ui_navigation.hpp"
#include "ui_textentry.hpp"
#include "ui_alphanum.hpp"
#include "external_app.hpp"
#include "ch.h"
// Thumb-1 only. Keep the qualified IPA policy. Lower register pressure
// in the HLOG overlay and avoid expanding repeated address expressions.
#if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("no-move-loop-invariants","no-tree-forwprop","no-if-conversion","no-tree-dominator-opts")
#endif
#include "hlog_catalog_adapter.hpp"
#include "hlog_navigation.hpp"
#include "neptun_ui_common.hpp"
#include "hlog_search.hpp"
#include "hlog_analysis.hpp"
#include "event_m0.hpp"
#include <cstring>
#include <new>
namespace ui::external_app::neptun_ui_lab {
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char scope_labels[]="USE ALL FILES\0SAVE EXCEPT MARKED\0SAVE ONLY MARKED\0CLEAR MARKS\0MOVE MARKED TO TRASH\0ANALYZE MARKED\0MARK ARCHIVE PAGE\0MARK ALL FILES\0INVERT MARKS";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static constexpr char action_words[]="\0OPEN\0SORT\0TOOLS\0FIND\0BACK\0INFO\0TIME\0VIEW\0CHG\0REN\0DEL\0FIRST\0-PAGE\0+PAGE\0LAST\0RESET\0START\0IGNORE\0MODE\0RECS\0FILES\0TRASH\0MORE\0ALL\0RESTORE\0";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char info_cells[]=
    "\001\000SCAN INFO / NHJ v4\0"
    "\003\000FREQUENCY / MHz\0"
    "\024\012TO\0"
    "\006\000RF SETTINGS / dB\0"
    "\011\000CONFIG / U1-U3 MHz\0";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char history_cells[]="\022\000EPOCH\0\022\013LNA VGA THR\0\022\027SEQ\0";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char frame_cells[]="\117\000Frames:\0\117\023Rank:\0";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char peak_cells[]="\117\000Max level\0\117\017Max delta\0";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char time_cells[]="\117\000~First:\0\117\017~Last:\0";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char analysis_cells[]="\116\000Background:\0\116\022Delta:\0";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char nav_cells[]=
    "\001\000RECORD NAV\0"
    "\063\000FIRST: LOG START\0"
    "\065\000-PAGE: 11 RECORDS BACK\0"
    "\067\000+PAGE: 11 RECORDS NEXT\0"
    "\071\000LAST: LOG END\0"
    "\034\000BACK KEY: CANCEL\0"
    "\035\000BG / DELTA\0";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char search_cells[]=
    "\001\000ARCHIVE SEARCH\0"
    "\011\000DATE / TIME\0"
    "\074\000File name:\0"
    "\015\000RESULT MODE\0"
    "\003\012MIN\0\103\025MAX\0\103\033NOT\0"
    "\064\000MHz\0\065\000dBFS\0\066\000BW kHz\0\067\000Delta\0\070\000Time(s)\0";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char flag_cells[]="\000\004AMP\0\021\025BG\0\000\003FM\0\007\013GSM\0\017\023W24\0\027\033W58";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char errors[]="\0DIRECTORY ERROR\0BAD / INCOMPLETE NHJ\0READ / CRC ERROR\0CLOSE ERROR\0RENAME FAIL / EXISTS\0KEYBOARD RAM LOW\0NO MARKS";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char metric_names[]="VISITED\0VALID\0BAD FILES\0SKIPPED\0READ\0FIFO\0STORE\0DET\0UNKNOWN\0LOSS LOGS\0STOP LOGS";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char ranks[]="STANDARD\0TOP 10 PEAK\0TOP 10 FRAMES\0TOP 10 FILES\0TOP 10 RECORDS";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char scopes[]="ALL FILES\0THIS FILE\0PERIOD\0MARKED ONLY\0EXCEPT MARKED\0SAVED ONLY\0SAVED EXCLUDE";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char ignore_words[]="IGNORE: ALL\0IGNORE: EXCLUDE\0IGNORE: ONLY";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char status_words[]="DONE / TURN PAGE\0CRC OK\0DONE / STOP\0DONE / BAD FILES\0PARTIAL / RF LOSS\0PARTIAL / IO\0PARTIAL / STOP\0STALE / READ ERROR\0TOP INCOMPLETE";
__attribute__((noinline,noipa)) static const char* word(const char* p,unsigned index){
    while(index--)p+=std::strlen(p)+1;
    return p;
}
namespace uc=neptun::ui_common;
namespace pal=uc::dark;
namespace an=neptun::analysis;
using Mode=catalog::Screen;
// Explicit app-owned, read-only placement: embedded NULs prevent normal string pooling.
// CI52 rejected anonymous .rodata; retain the qualified linker/placement checks.
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.number_scripts"))) static const char info_number_script[]="\000\221\033STEP kHz\0" "\360\222\043MRG kHz\0" "\200\030\061LNA\0" "\210\031\071VGA\0" "\220\032\051THR\0";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.number_scripts"))) static const char history_number_script[]="\240\054\025FIFO\0" "\260\256\034STORE\0" "\240\060\045DET\0" "\260\262\054STOP\0\0\0"; // Two trailing pad bytes keep the linked M0 section word-sized.
static constexpr size_t heap_reserve=2048;
static size_t free_heap(){size_t pool=0;chHeapStatus(nullptr,&pool);return pool+chCoreStatus();}
__attribute__((noinline,noipa)) static View* push_owned(NavigationView& nav,View* view){return nav.push_view(std::unique_ptr<View>(view));}
class Page final:public Widget {
public:
    explicit Page(NavigationView& nav):Widget({0,0,240,280}),nav_(nav){set_focusable(true);}
    void begin(){reload_catalog();if(!source_.picks.begin(source_))error_=Error::invalid;}
    void search_tick(){if(mode()==Mode::search_run&&search_.running()){search_.step(source_);if(!search_.running())finish_search_page();else set_dirty();}else if(mode()==Mode::records&&analysis_state_==1)analysis_step();}
    void invalidate(){force_=true;}
    void on_focus() override{set_dirty();}
    bool on_key(KeyEvent key) override{
        if(key==KeyEvent::Back){back();return true;}
        if(key==KeyEvent::Select){activate();return true;}
        if(key==KeyEvent::Up){
            if(!field_)return false; // SDK focus manager owns the system header.
            if(mode()==Mode::search){if(field_>=20)field_=19;else if(field_>=18)--field_;else if(field_>=16)field_=13;else if(field_>=4)field_-=3;else field_=0;}
            else field_=0;
            set_dirty();return true;
        }
        if(key==KeyEvent::Left){if(field_)--field_;else field_=max_field();set_dirty();return true;}
        if(key==KeyEvent::Down&&mode()==Mode::search&&field_<20){field_=field_==0?1:field_<=12?field_+3:field_<=15?16:field_<=17?18:field_+1;set_dirty();return true;}
        if(key==KeyEvent::Down||key==KeyEvent::Right){field_=field_==max_field()?0:field_+1;set_dirty();return true;}
        return false;
    }
    bool on_encoder(EncoderEvent delta) override{
        if(!delta)return true;
        const Mode m=mode();
        if(m==Mode::files&&field_==0)move_file(delta);
        else if(m==Mode::records&&field_==0)move_record(delta);
        else if(m==Mode::records&&field_==1)cycle_analysis(delta>0);
        else if(m==Mode::history&&field_==0)move_change(delta);
        else if(m==Mode::search_results&&field_==0)move_result(delta);
        else if(m==Mode::confirm)field_=field_?0:1;
        else return on_key(delta>0?KeyEvent::Right:KeyEvent::Left);
        set_dirty();return true;
    }
    bool on_touch(TouchEvent t) override{
        const int x=t.point.x()-screen_rect().left(),y=t.point.y()-screen_rect().top();
        const bool inside=x>=0&&x<240&&y>=0&&y<280;
        const Mode m=mode();
        const unsigned action=inside&&m==Mode::tools&&y>=80&&y<224?unsigned(y-80)/16u:inside&&y>=248?(m==Mode::confirm?unsigned(x>=120):m==Mode::search_run?0u:m==Mode::tools?9u:action_start()+unsigned(x)/(60)):(inside&&m==Mode::record_nav&&y>=208&&y<240?4u:inside&&m==Mode::search?search_touch(x,y):UINT32_MAX);
        if(t.type==TouchEvent::Type::End){const bool run=touch_armed_&&m==touch_mode_&&action==touch_field_&&field_==action;touch_armed_=false;if(run)activate();return true;}
        if(t.type==TouchEvent::Type::Move){if(m!=touch_mode_||action!=touch_field_)touch_armed_=false;return true;}
        touch_armed_=false;if(!inside)return false;focus();
        if(action!=UINT32_MAX){if(action>max_field())return true;field_=action;touch_mode_=m;touch_field_=field_;touch_armed_=true;set_dirty();return true;}
        if(m==Mode::confirm)return true;
        if(m==Mode::search_results&&!quality_page_&&y>=32&&y<(search_.ranking()?192:176)){const unsigned n=unsigned(y-32)/16;if(n<result_used()){field_=0;result_row_=n;}}
        else if(m==Mode::files&&y>=16&&y<160){const unsigned n=unsigned(y-16)/16;if(n<archive_.page().count()){field_=0;file_row_=n;}}
        else if(m==Mode::history&&y>=32&&unsigned(y-32)<16*change_count_){field_=0;move_change((y-32)/16);}
        else if(m==Mode::records&&y>=0&&y<16&&x>=24&&x<64){enter(Mode::record_nav);}
        else if(m==Mode::records&&y>=32&&y<208){const unsigned n=unsigned(y-32)/16;if(n<view_.count()){field_=0;const int d=int(n)-int(view_.selected().ordinal-view_.first());move_record(d);}}
        else if(m==Mode::records&&y>=224&&y<240){field_=0;cycle_analysis(true);}
        set_dirty();return true;
    }
    void paint(Painter& p) override{
        const Mode m=mode();
        dirty_bands_=redraw_mask(m);
        if(!dirty_bands_)return;
        paint_target_=&p;const auto origin=screen_rect();paint_x_=origin.left();paint_y_=origin.top();
        // Clear only invalid bands. A full refresh is reserved for screen changes or parent repaint.
        // Populated observation rows are completely overwritten by padded glyphs.
        unsigned direct=0,top=32;if(m==Mode::files){direct=archive_.page().count();top=16;}else if(m==Mode::records)direct=view_.count();else if(m==Mode::history)direct=change_count_;else if(m==Mode::search_results&&!quality_page_)direct=result_used();
        for(unsigned y=0;y<280;y+=16)if((y<top||y>=top+direct*16)&&dirty_bands_&(1u<<(y/16)))rect(0,y,240,y==272?8:16,pal::background);
        if(m==Mode::files)paint_files();
        else if(m==Mode::records)paint_records();
        else if(m==Mode::info)paint_info();
        else if(m==Mode::history)paint_history();
        else if(m==Mode::tools)paint_tools();
        else if(m==Mode::record_nav)paint_nav();
        else if(m==Mode::search)paint_search();
        else if(m==Mode::search_run)paint_search_run();
        else if(m==Mode::search_results)paint_results();
        else paint_confirm();
        paint_target_=nullptr;
    }
private:
    enum class Error:uint8_t{none,directory,invalid,read,close,rename,ram,empty};
    Mode mode()const{return navigation_.current();}
    static unsigned search_touch(int x,int y){
        if(y>=16&&y<32)return 0;
        if(y>=48&&y<128)return 1+3*(unsigned(y-48)/16u)+unsigned(x>=144)+unsigned(x>=216);
        if(y>=144&&y<176)return 16+unsigned(x>=120);
        if(y>=176&&y<192)return 18;
        if(y>=192&&y<224)return 19;
        return UINT32_MAX;
    }
    unsigned action_start()const{return catalog::control_start(mode());}
    unsigned max_field()const{return catalog::control_max(mode(),hit_view_);}
    static constexpr uint32_t all_bands=(1u<<18)-1,buttons_bands=7u<<15;
    uint32_t redraw_mask(Mode m){
        const bool changed=m!=paint_mode_||force_, focus=field_!=paint_field_;
        paint_mode_=m;paint_field_=field_;force_=false;
        if(m==Mode::search_run)return changed?all_bands:0x3ffeu|(focus?buttons_bands:0u);
        // Only the observation window scrolls without reloading the page.
        const bool records=m==Mode::records, files=m==Mode::files;
        if(!files&&!records&&m!=Mode::search_results&&m!=Mode::history)return all_bands;
        const unsigned first=records?view_.first():0;
        const unsigned sel=records?(view_.count()?view_.selected().ordinal-first:0):files?file_row_:result_row_;
        const uint32_t row=1u<<((files?1u:2u)+(sel<11?sel:0));
        uint32_t mask=0;
        if(changed||first!=paint_first_)mask=all_bands;
        else if(row!=paint_row_)mask=row|paint_row_|(records?0x6001u:0x7c01u);
        if(focus)mask|=buttons_bands|1u|(files?row:records?0x6000u:0u);
        const unsigned status=analysis_mode_|(analysis_state_<<4)|(unsigned(error_)<<8)|(unsigned(search_error_)<<16);
        if(status!=paint_status_)mask|=1u<<14;
        paint_first_=first;paint_row_=row;paint_status_=status;
        return mask;
    }
    void enter(Mode m){invalidate();(void)navigation_.enter(m);field_=0;touch_armed_=false;if(m==Mode::records)analysis_sync();set_dirty();}
    void back(){if(mode()==Mode::files&&archive_.list){switch_list(archive_.list-1);return;}if(mode()==Mode::search_run){stop_search();return;}if(mode()==Mode::search_results){if(quality_page_){quality_page_=false;invalidate();set_dirty();}else search_editor();return;}if(mode()==Mode::search){end_search();return;}if(hit_view_&&navigation_.depth()<=2){back_from_hit();return;}if(!navigation_.back()){nav_.pop();return;}field_=0;touch_armed_=false;if(mode()==Mode::files&&!source_.close())error_=Error::close;if(mode()==Mode::records)analysis_sync();set_dirty();}
    void files_after_error(Error e){if(hit_view_){back_from_hit();search_error_=true;return;}error_=e;navigation_.reset();field_=0;if(!source_.close())error_=Error::close;set_dirty();}
    const ArchiveRow* selected_file()const{return file_row_<archive_.page().count()?&archive_.page().row(file_row_):nullptr;}
    void reload_catalog(catalog::Side side=catalog::Side::all,const catalog::CatalogKey* anchor=nullptr,bool last=false){
        navigation_.reset();field_=0;file_row_=0;error_=Error::none;invalidate();
        if(!archive_.load(source_,sort_,side,anchor)){error_=archive_.close_failed()?Error::close:Error::directory;set_dirty();return;}
        if(last&&archive_.page().count())file_row_=archive_.page().count()-1;
        set_dirty();
    }
    void move_file(int32_t d){
        while(d&&archive_.page().count()){
            if(d>0){
                if(unsigned(file_row_)+1u<archive_.page().count())++file_row_;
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
    __attribute__((noinline)) bool open_view(uint32_t ordinal=0,const sr::Query* query=nullptr){analysis_state_=0;if(!view_.open(source_,ordinal,&analysis_,query_.ignore,query))return false;refresh_origin();analysis_state_=2;return true;}
    void open_log(){const auto* row=selected_file();if(!row)return;error_=Error::none;
        if(!source_.open(row->key.name)||!open_view()){files_after_error(Error::invalid);return;}
        std::strcpy(active_name_,row->key.name);absolute_=true;change_first_=0;change_count_=0;enter(Mode::info);
    }
    void move_record(int32_t delta){if(!view_.move(source_,delta))files_after_error(Error::read);else analysis_sync();}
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
        std::strcpy(action_name_,name);edit_text_.assign(name+7,std::strlen(name)-11);edit_row_=255;
        open_keyboard(HlogSource::name_capacity-12,ENTER_KEYBOARD_MODE_ALPHA);
    }
    __attribute__((noinline)) void open_keyboard(unsigned length,uint8_t keyboard_mode){
        text_prompt(nav_,edit_text_,length,keyboard_mode,[this](std::string& s){if(edit_row_==255){rename_done(s);invalidate();set_dirty();return;}input_error_=parse_search(edit_row_,s);search_error_=input_error_!=nullptr;invalidate();set_dirty();});
    }
    void rename_done(const std::string& stem){
        char name[HlogSource::name_capacity]{};const size_t n=stem.size();
        if(!n||n>sizeof(name)-12){error_=Error::rename;set_dirty();return;}
        std::memcpy(name,"HUNTER_",7);std::memcpy(name+7,stem.data(),n);std::memcpy(name+7+n,".nhj",5);
        if(std::strlen(name)!=n+11||!source_.rename_log(action_name_,name)){error_=Error::rename;set_dirty();return;}
        auto key=selected_file()->key;
        for(unsigned i=0;i<page_count_;++i)
            if(!std::strcmp(page_names_[i],key.name))std::strcpy(page_names_[i],name);
        std::strcpy(key.name,name);
        reload_catalog(catalog::Side::at_or_after,&key);
    }
    void switch_list(unsigned list){
        if(!archive_.list){
            const auto& page=archive_.page();
            page_count_=page.count();
            for(unsigned i=0;i<page_count_;++i)std::strcpy(page_names_[i],page.row(i).key.name);
        }
        archive_.list=list;
        reload_catalog();
        if(!source_.picks.begin(source_))error_=Error::invalid;
    }
    void refresh(bool ok){
        reload_catalog();
        if(!ok){(void)source_.picks.begin(source_);error_=Error::invalid;}
    }
    // Operation 1 moves into TRASH, 2 restores and 3 permanently removes.
    void confirm_batch(unsigned op){
        batch_=op;
        if(!source_.picks.batch(source_,op,false,batch_count_,batch_bytes_)){
            error_=Error::invalid;set_dirty();return;
        }
        if(batch_count_)enter(Mode::confirm);
        else {error_=Error::empty;set_dirty();}
    }
    void file_action(){
        const auto list=archive_.list;
        auto& set=source_.picks;
        if(!field_){
            const auto* row=selected_file();if(!row)return;
            if(!set.toggle(source_,row->key.name,false,list==2))error_=Error::invalid;
            else if(list==1){
                const auto key=row->key;
                reload_catalog(catalog::Side::at_or_after,&key);
                if(!archive_.page().count()&&archive_.page().total())reload_catalog();
            }
            else {archive_.flip(file_row_);error_=Error::none;}
            invalidate();set_dirty();return;
        }
        if(!list){
            if(field_==1)open_log();
            else if(field_==2)toggle_sort();
            else switch_list(1);
        }else if(field_==1)back();
        else if(list==2){
            if(field_==2)refresh(set.mark_all(source_,false,true));
            else confirm_batch(field_-1);
        }else if(field_==2)begin_rename();
        else if(field_==3)switch_list(2);
        else {
            if(!set.batch(source_,1,false,batch_count_,batch_bytes_))error_=Error::invalid;
            enter(Mode::tools);
        }
    }
    void tools_action(){
        if(field_>=9){back();return;}
        auto& set=source_.picks;
        bool ok=true;
        if(field_<=2)ok=set.apply(source_,fac::Op(field_));
        else if(field_==3)ok=set.clear(source_);
        else if(field_==4){confirm_batch(1);return;}
        else if(field_==5){back();begin_search_editor();query_.scope=sr::Scope::only;return;}
        else if(field_==6){
            for(unsigned i=0;ok&&i<page_count_;++i)ok=set.toggle(source_,page_names_[i],true);
        }else ok=set.mark_all(source_,field_==8);
        refresh(ok);
    }
    void confirm_delete(){
        if(!field_){back();return;}
        refresh(source_.picks.confirm(source_,batch_,batch_count_,batch_bytes_));
    }
    void activate(){
        const Mode m=mode();
        if(m==Mode::search){if(field_==23){query_.ignore=fac::Filter((unsigned(query_.ignore)+1)%3);set_dirty();}else if(field_<20)edit_filter(field_);else if(field_==20)end_search();else if(field_==21)reset_search();else if(field_==22){file_results_=true;start_search_page(0,0,0);}return;}
        if(m==Mode::search_run){stop_search();return;}
        if(m==Mode::search_results){
            if(quality_page_||field_==4){quality_page_=!quality_page_;invalidate();set_dirty();return;}
            if(field_==1)search_editor();
            else if(field_==2){
                if(search_.ranking())rank_mode_=rank_mode_==4?1:rank_mode_+1;
                else file_results_=!file_results_;
                result_row_=0;invalidate();set_dirty();
            }else if(search_.ranking())find_rank();
            else open_result();
            return;
        }
        if((m==Mode::files&&!archive_.list&&field_==4)||(m==Mode::records&&!hit_view_&&field_==6)){begin_search_editor();return;}
        if(m==Mode::confirm){confirm_delete();return;}
        if(m==Mode::files){file_action();return;}
        if(m==Mode::tools){tools_action();return;}
        if(m==Mode::record_nav){if(field_==4)back();else record_nav(field_);return;}
        if(m==Mode::records){if(field_<=1)cycle_analysis(true);else if(field_==2)enter(Mode::record_nav);else if(field_==3)back();else if(field_==4)enter(Mode::info);else if(field_==5){absolute_=!absolute_;invalidate();}}
        else if(m==Mode::info){if(field_==0)back();else if(field_==1)enter(Mode::records);else if(field_==2){enter(Mode::history);load_changes(change_first_);}}
        else if(m==Mode::history){if(field_==0)move_change(1);else if(field_==1)back();else if(field_==2)enter(Mode::info);else if(field_==3)enter(Mode::records);}
        set_dirty();
    }
    void load_changes(uint32_t first){invalidate();error_=Error::none;change_count_=0;change_first_=first;uint32_t seen=0;hm::ArchiveFrame f{};
        for(uint32_t i=3;i<view_.info().frames-1;++i){if(!source_.read_at(i,f)){error_=Error::read;break;}if((f.raw(0)&255)!=hm::ArchiveFrame::live_settings)continue;
            if(!f.valid(hm::ArchiveFrame::live_settings,i)){error_=Error::read;break;}
            if(seen++<first)continue;
            changes_[change_count_++]=f;if(change_count_==8)break;}
    }
    void move_change(int32_t d){const uint32_t total=view_.info().settings_changes;if(!total)return;const uint32_t distance=d<0?0u-uint32_t(d):uint32_t(d);const uint32_t dest=d<0?(distance>change_first_?0:change_first_-distance):(distance>=total-change_first_?total-1:change_first_+distance);if(dest!=change_first_)load_changes(dest);}
    // Private drawing ABI: this + three 32-bit words fit the Cortex-M0 argument registers.
    // All layout coordinates are local, and all numeric fields use x<240, y<280, width<=10.
    static constexpr uint32_t xy(int x,int y){return uint32_t(uint16_t(x))|(uint32_t(uint16_t(y))<<16);}
    static constexpr uint32_t colors(uint16_t fg,uint16_t bg){return uint32_t(fg)|(uint32_t(bg)<<16);}
    __attribute__((noinline)) void draw_rect(uint32_t pos,uint32_t size,uint16_t c){
        const int x=int16_t(pos),w=uint16_t(size),h=uint16_t(size>>16);int y=int16_t(pos>>16);
        const int end=y+h;while(y<end){const int stop=(y/16+1)*16;const int next=stop<end?stop:end;
            if(dirty_bands_&(1u<<(y/16))){paint_target_->fill_rectangle({Coord(paint_x_+x),Coord(paint_y_+y),Coord(w),Coord(next-y)},Color{c});}
            y=next;}
    }
    __attribute__((always_inline)) void rect(int x,int y,int w,int h,uint16_t c){draw_rect(xy(x,y),xy(w,h),c);}
    __attribute__((noinline)) void draw_text(uint32_t pos,const char* s,uint32_t ink){
        const int x=int16_t(pos),y=int16_t(pos>>16);if(x<0||x>=240||y<0||y>264||!(dirty_bands_&(1u<<(y/16))))return;
        const size_t n=std::strlen(s),max=unsigned(240-x)/8;paint_target_->draw_string({Coord(paint_x_+x),Coord(paint_y_+y)},style().font,Color{uint16_t(ink)},Color{uint16_t(ink>>16)},std::string_view(s,n<max?n:max));
    }
    __attribute__((always_inline)) void text(int x,int y,const char* s,uint16_t c=pal::primary,uint16_t bg=pal::background){draw_text(xy(x,y),s,colors(c,bg));}
    static constexpr uint32_t numeric_pos(int x,int y,unsigned width){return unsigned(x)|(unsigned(y)<<8)|(width<<17);}
    __attribute__((noinline)) void draw_number(uint32_t pos,uint32_t v,uint32_t ink){const unsigned width=pos>>17;char s[12];hlog_unsigned(s,width,v);s[width]=0;draw_text(xy(pos&255u,(pos>>8)&511u),s,ink);}
    __attribute__((always_inline)) void number(int x,int y,uint32_t v,unsigned width,uint16_t c=pal::primary,uint16_t bg=pal::background){draw_number(numeric_pos(x,y,width),v,colors(c,bg));}
    // Common label/value pair: coordinates are multiples of the 8x16 font cell.
    __attribute__((noinline)) void numeric_field(uint32_t layout,const char* key,uint32_t v){
        const unsigned y=((layout>>10)&31u)*16u;draw_text(xy((layout&31u)*8u,y),key,colors(pal::muted,pal::background));
        draw_number(numeric_pos(((layout>>5)&31u)*8u,y,layout>>15),v,colors(pal::primary,pal::background));
    }
    __attribute__((noinline,noipa)) void frame_numbers(const hm::ArchiveFrame& f,const char* script,unsigned count){
        while(count--){const uint32_t bits=uint8_t(script[0])|(uint32_t(uint8_t(script[1]))<<8)|(uint32_t(uint8_t(script[2]))<<16);const char* label=script+3;numeric_field(bits&0x7ffffu,label,f.word(bits>>19));script=label+std::strlen(label)+1;}
    }
    __attribute__((always_inline)) void field_number(int x,int y,const char* key,int vx,uint32_t v,unsigned width){numeric_field(unsigned(x/8)|(unsigned(vx/8)<<5)|(unsigned(y/16)<<10)|(width<<15),key,v);}
    static constexpr uint32_t button_spec(unsigned x,unsigned y,unsigned w,bool focus,bool destructive=false,bool align=false){return x|(y<<8)|(w<<17)|(unsigned(focus)<<25)|(unsigned(destructive)<<26)|(unsigned(align)<<27);}
    __attribute__((noinline)) void draw_button(uint32_t spec,const char* label){
        if(!*label)return;
        const int x=spec&255u,y=(spec>>8)&511u,w=(spec>>17)&255u;const bool active=spec&(1u<<25),destructive=spec&(1u<<26);
        const auto ink=uc::button(active,destructive);rect(x,y,w,32,ink.bg);if(active)rect(x,y,w,2,destructive?pal::danger:pal::accent);
        int dx=(w-int(std::strlen(label))*8)/2;if(spec&(1u<<27))dx&=~7;text(x+dx,y+8,label,ink.fg,ink.bg);
    }
    static_assert(sizeof(action_words)<=256,"byte action offsets");
    static constexpr unsigned action_id(const char* title){
        for(unsigned i=0;i<sizeof(action_words);){
            unsigned j=0;
            while(title[j]&&title[j]==action_words[i+j])++j;
            if(!title[j]&&!action_words[i+j])return i;
            while(action_words[i])++i;
            ++i;
        }
        return 0;
    }
    static constexpr unsigned strip(const char* a,const char* b,const char* c,const char* d){
        return action_id(a)|(action_id(b)<<8)|(action_id(c)<<16)|(action_id(d)<<24);
    }
    // All four button identifiers are packed in one register.
    __attribute__((noinline,noipa)) void buttons(unsigned ids){
        const auto first=action_start();
        for(unsigned i=0;i<4;++i,ids>>=8)
            draw_button(button_spec(i*60+1,248,58,field_==first+i),action_words+(ids&255u));
    }
    // Cell stream: style/row, column and NUL-terminated text. Style 0 = section.
    __attribute__((noinline,noipa)) void captions(const char* items){
        while(*items){
            const unsigned cmd=uint8_t(items[0])-1,x=uint8_t(items[1])*8;
            const unsigned y=(cmd&15u)*16u,style=cmd>>4;
            items+=2;
            if(!style)rect(0,y,240,16,pal::panel);
            if(!style||style==4)text(x,y,items,pal::accent,pal::panel);
            else text(x,y,items,style==1?pal::muted:style==2?pal::accent:pal::primary);
            items+=std::strlen(items)+1;
        }
    }
    void heading(const char* label){group(0,label);}
    void count(uint32_t current,uint32_t total){char s[22];const unsigned n=uc::counter(s,current,total);text(240-int(n*8),0,s,pal::primary,pal::panel);}
    void group(int y,const char* label){rect(0,y,240,16,pal::panel);text(0,y,label,pal::accent,pal::panel);}
    __attribute__((noinline)) void draw_label(uint32_t layout,const char* key,const char* val){const unsigned y=((layout>>5)&31u)*16u;draw_text(xy(0,y),key,colors(pal::muted,pal::background));draw_text(xy((layout&31u)*8u,y),val,colors(uint16_t(layout>>10),pal::background));}
    __attribute__((always_inline)) void label(int y,const char* key,const char* val,int x=64,uint16_t c=pal::primary){draw_label(unsigned(x/8)|(unsigned(y/16)<<5)|(uint32_t(c)<<10),key,val);}
    void duration_line(int y,const char* key,uint32_t ms){char s[15];uc::duration(s,ms);label(y,key,s,104,pal::time);}
    void error_line(int y){
        text(0,y,word(errors,unsigned(error_)),pal::danger);
    }
    void preview_lines(const HlogPreview& v,int y){if(!v.valid){text(0,y,"NO VALID SUMMARY",pal::warning);return;}char t[18];hlog_stamp(t,v.start);label(y,"START",t,64,pal::time);hlog_stamp(t,v.end);label(y+16,"~END",t,64,pal::time);field_number(0,y+32,"RECORDS",72,v.observations,10);duration_line(y+48,"DURATION",v.duration);}
    void file_leaf(int y,const ArchiveRow& row,bool sel){const auto ink=uc::row(sel);
        const char* stem=row.key.name+7;const size_t n=std::strlen(stem)-4;char line[31];std::memset(line,' ',30);line[30]=0;char* leaf=line+1;
        // Keep the actual stem in every list. The RTC and duration belong to
        // the independent passport, never inferred by parsing a filename.
        std::memcpy(leaf,stem,n>27?26:n);if(n>27)leaf[26]='~';
        text(0,y,line,ink.fg,ink.bg);if(row.marked)text(224,y,"+",pal::success,ink.bg);if(sel&&field_==0)rect(0,y,2,16,pal::accent);
    }
    void paint_files(){const auto& page=archive_.page();const auto list=archive_.list;heading(!list?"ARCHIVE":list==1?"TOOLS":"TRASH");count(page.count()?page.first()+file_row_+1:0,page.total());
        for(unsigned i=0;i<page.count();++i)if(dirty_bands_&(1u<<(i+1)))file_leaf(16+int(i)*16,page.row(i),i==file_row_);
        if(page.total()>page.count()){const auto thumb=uc::scroll_thumb(page.first(),page.count(),page.total(),144);rect(236,16,4,144,pal::panel);rect(236,16+int(thumb.offset),4,int(thumb.length),pal::muted);}
        rect(0,160,240,1,pal::divider);text(0,160,"UNVERIFIED",pal::warning);text(216,160,sort_==catalog::Sort::newest?"NEW":"OLD",pal::muted);
        const auto* row=selected_file();
        if(row){
            if(std::strlen(row->key.name)>38)text(88,160,row->key.name+33,pal::time);
            preview_lines(row->preview,176);
        }else text(0,176,"NO NHJ FILES",pal::muted);
        if(error_!=Error::none){rect(0,224,240,16,pal::background);error_line(224);}buttons(!list?strip("OPEN","SORT","TOOLS","FIND"):list==1?strip("BACK","REN","TRASH","MORE"):strip("BACK","ALL","RESTORE","DEL"));
    }
    void refresh_origin(){const auto& i=view_.info();origin_key_=i.has_origin?hm::validated_origin_key(i.origin):0;}
    uint32_t observation_stamp(uint32_t ms)const{return ck::add(origin_key_,ms/1000u);}
    void cycle_analysis(bool forward){analysis_mode_=forward?(analysis_mode_==4?0:analysis_mode_+1):(analysis_mode_?analysis_mode_-1:4);}
    void analysis_sync(){
        if(!view_.selected().ordinal)return;
        bool have=analysis_state_!=0;
        for(unsigned i=0;have&&i<view_.count();++i)have=analysis_.find(view_.row(i).frame.word(0))!=nullptr;
        if(have)return;
        analysis_.reset();for(unsigned i=0;i<view_.count();++i)analysis_.seed(view_.row(i).frame.word(0));
        reset_archive_reader(analysis_reader_);analysis_index_=0;analysis_state_=1;
    }
    void analysis_step(){
        const auto n=view_.info().frames;if(source_.frames()!=n){analysis_state_=3;set_dirty();return;}
        for(unsigned budget=128;budget&&analysis_index_<n;--budget){hm::ArchiveFrame f{};hunter_pro::p02::Observation o{};uint32_t merge=0;bool obs=false;
            if(!source_.read_at(analysis_index_,f)||!analysis_reader_.consume(f,o,merge,obs)){analysis_state_=3;set_dirty();return;}
            if(obs&&view_.accepts(o))hm::collect_analysis(analysis_,f,o,true);
            ++analysis_index_;
        }
        if(analysis_index_==n){analysis_state_=analysis_reader_.complete()&&analysis_reader_.observations()==view_.info().footer.word(0)?2:3;set_dirty();}
    }
    void analytic_time(int x,uint32_t ms){char t[10];record_clock(t,observation_stamp(ms));text(x,224,t+1,pal::time,pal::panel);}
    __attribute__((noinline)) void panel_db(uint32_t pos,int32_t v,uint16_t c){char db[7];hlog_db(db,v);draw_text(pos,db,colors(c,pal::panel));}
    void signal_detail(const hm::ArchiveFrame& f){
        const int32_t level=hm::ArchiveEntry::signed32(f.word(5)),bg=hm::ArchiveEntry::signed32(f.word(6));
        rect(0,208,240,16,pal::panel);captions(analysis_cells);panel_db(xy(88,208),bg,pal::primary);panel_db(xy(192,208),an::saturated_delta(level,bg),pal::success);
    }
    void paint_analysis(){
        const auto& f=view_.selected().frame;
        signal_detail(f);rect(0,224,240,16,pal::panel);
        if(analysis_state_!=2){text(0,224,analysis_state_==3?"Not available":"Analyzing...",pal::muted,pal::panel);return;}
        const auto* a=analysis_.find(f.word(0));if(!a||!a->count){text(0,224,"Not available",pal::muted,pal::panel);return;}
        const auto mode=analysis_mode_;
        if(mode==0){
            const auto rank=analysis_.rank(*a);captions(frame_cells);
            if(analysis_.counts_valid())number(56,224,a->count,10,pal::time,pal::panel);
            else text(56,224,"N/A",pal::time,pal::panel);
            if(rank)number(192,224,rank,2,pal::time,pal::panel);
            else text(192,224,"N/A",pal::time,pal::panel);
        }else if(mode==1){
            captions(peak_cells);panel_db(xy(72,224),a->peak,pal::primary);panel_db(xy(192,224),a->delta,pal::success);
        }else if(mode==2){
            captions(time_cells);analytic_time(56,a->first);analytic_time(168,a->last);
        }else if(mode==3){
            char t[15];if(a->count==1)std::strcpy(t,"UNKNOWN");else uc::duration(t,a->last-a->first,false);
            text(0,224,"Time span:",pal::muted,pal::panel);text(80,224,t,pal::time,pal::panel);
        }else{
            const unsigned ignored=f.word(7)>>16;
            text(0,224,"Ignored at event:",pal::muted,pal::panel);
            text(144,224,ignored==2?"YES":ignored==1?"NO":"UNKNOWN",ignored==2?pal::warning:pal::muted,pal::panel);
        }
    }
    __attribute__((noinline)) void render_record(unsigned layout,const hm::ArchiveFrame& f,const char* t){
        const int y=layout&511u;const bool sel=layout&512u;const auto ink=uc::row(sel);char clock[11],freq[9],db[8];const auto n=std::strlen(t);std::memcpy(clock,t,n);std::memset(clock+n,' ',10-n);clock[10]=0;hlog_freq(freq,f.word(0));char d[7];hlog_db(d,hm::ArchiveEntry::signed32(f.word(5)));std::memcpy(db,d,6);db[6]=' ';db[7]=0;
        text(0,y,clock,uc::row(sel,pal::time).fg,ink.bg);text(80,y,freq,uc::row(sel,pal::accent).fg,ink.bg);text(144,y,db,ink.fg,ink.bg);
        if(f.word(2))number(200,y,f.word(2),5,ink.fg,ink.bg);else text(200,y,"  ---",ink.fg,ink.bg);
    }
    __attribute__((noinline)) void record_clock(char (&t)[10],uint32_t key){std::memcpy(t,"~--:--:--",10);if(!key)return;const auto sec=ck::tod(key);hlog_digits(t+1,2,sec/3600u);hlog_digits(t+4,2,sec/60u%60u);hlog_digits(t+7,2,sec%60u);}
    void record_head(const char* clock,bool search){text(0,16,clock,pal::muted);text(96,16,"MHz",pal::muted);text(152,16,"dBFS",pal::muted);text(search?200:192,16,search?"BW k":"BW kHz",pal::muted);}
    void paint_records(){heading("REC NAV");if(field_==2){rect(24,0,32,16,pal::selection);text(32,0,"NAV",pal::primary,pal::selection);}count(view_.selected().ordinal,view_.info().observations);
        record_head(absolute_?"~TIME":"t(s)",false);
        if(!view_.count())text(0,32,"NO RECORDS",pal::warning);
        for(unsigned j=0;j<view_.count();++j){if(!(dirty_bands_&(1u<<(j+2))))continue;const auto& row=view_.row(j);const auto& f=row.frame;const int y=32+j*16;const bool sel=row.ordinal==view_.selected().ordinal;
            char t[10];if(absolute_)record_clock(t,observation_stamp(f.word(1)));else hlog_time(t,f.word(1));
            render_record(unsigned(y)|(unsigned(sel)<<9),f,t);}
        if(view_.selected().ordinal)paint_analysis();
        const auto thumb=uc::scroll_thumb(view_.first()?view_.first()-1:0,view_.count(),view_.info().observations,240);rect(0,241,240,3,pal::panel);if(thumb.length)rect(int(thumb.offset),241,int(thumb.length),3,pal::accent);
        buttons(hit_view_?strip("BACK","INFO","TIME",""):strip("BACK","INFO","TIME","FIND"));
    }
    void paint_info(){captions(info_cells);const auto& i=view_.info();const auto& h=i.header;const auto& c=i.context;
        char f[9],stamp[18];hlog_stamp(stamp,{c.word(0),c.word(1)});label(16,"START",stamp,64,pal::time);hlog_freq(f,h.word(1));text(0,48,f,pal::accent);hlog_freq(f,h.word(2));text(112,48,f,pal::accent);
        frame_numbers(h,info_number_script,5);
        const unsigned flags=h.word(8);
        field_number(64,112,"ATT",96,(flags>>1)&127u,3);
        const unsigned bits=(flags&1u)|((flags>>7)&2u)|(c.word(3)<<2);
        const char* tag=flag_cells;
        for(unsigned j=0;j<6;++j){
            const unsigned x=uint8_t(tag[0])*8,vx=uint8_t(tag[1])*8,y=j<2?112:144;
            const bool on=bits&(1u<<j);
            text(x,y,tag+2,pal::muted);text(vx,y,on?"ON":"OFF",on||j<2?pal::primary:pal::muted);
            tag+=std::strlen(tag+2)+3;
        }
        label(160,"SOUND",c.word(4)==0?"OFF":c.word(4)==1?"BEEP":"TWO-TONE",56);field_number(144,160,"IGN",176,c.word(6),3);
        for(unsigned j=0;j<3;++j){const int y=176+j*16;char name[]="U1";name[1]=char('1'+j);const bool on=c.word(5)&(1u<<j);text(0,y,name,pal::muted);text(24,y,on?"ON":"OFF",on?pal::primary:pal::muted);hlog_freq(f,i.ranges.word(j*2));text(56,y,f,on?pal::accent:pal::muted);hlog_freq(f,i.ranges.word(j*2+1));text(144,y,f,on?pal::accent:pal::muted);}
        field_number(0,224,"CHANGES",72,i.settings_changes,8);field_number(144,224,"STOP",184,i.footer.word(5),7);buttons(strip("BACK","VIEW","CHG",""));
    }
    void paint_history(){heading("CHANGES");const auto& f=view_.info().footer;
        if(!change_count_){text(0,32,error_==Error::none?"NO CHANGES":"HISTORY ERROR",error_==Error::none?pal::muted:pal::danger);group(64,"SESSION SUMMARY");duration_line(80,"DURATION",f.word(1));field_number(0,96,"RECORDS",72,view_.info().observations,10);}
        else{captions(history_cells);
            for(unsigned i=0;i<change_count_;++i){if(!(dirty_bands_&(1u<<(i+2))))continue;const auto& a=changes_[i];char row[31];std::memset(row,' ',30);row[30]=0;hlog_unsigned(row,10,a.word(1));for(unsigned j=0;j<3;++j)hlog_unsigned(row+11+j*4,3,a.word(j+2));hlog_unsigned(row+23,7,a.word(0));const auto ink=uc::row(i==0);text(0,32+i*16,row,ink.fg,ink.bg);}}
        count(change_count_?change_first_+1:0,view_.info().settings_changes);
        if(change_count_)field_number(0,160,"EPOCH",56,changes_[0].word(1),10);
        frame_numbers(f,history_number_script,4);if(change_count_)duration_line(208,"DURATION",f.word(1));if(error_!=Error::none)error_line(224);else text(0,224,"EPOCH ONLY / NO RTC",pal::muted);buttons(strip("BACK","INFO","VIEW",""));
    }
    void full_name(int y,const char* name){char line[31]{};const size_t n=std::strlen(name);std::memcpy(line,name,n>30?30:n);text(0,y,line,pal::time);if(n>30)text(0,y+16,name+30,pal::time);}
    __attribute__((noinline)) void batch_totals(int y){
        field_number(0,y,"MARKED",64,batch_count_,10);
        text(0,y+16,"BYTES",pal::muted);wide_number(80,y+16,batch_bytes_);
    }
    void paint_tools(){
        heading("MORE");
        if(const auto* row=selected_file())full_name(16,row->key.name);
        batch_totals(48);
        const auto scope=source_.picks.scope();
        text(152,48,!source_.picks.valid()?"ERROR":scope==fac::Op::all?"ALL":scope==fac::Op::only?"ONLY":"EXCLUDE",pal::warning);
        const char* label=scope_labels;
        for(unsigned i=0;i<9;++i){
            const auto ink=uc::row(field_==i);
            const int y=80+int(i)*16;
            rect(0,y,240,16,ink.bg);
            text(8,y,label,ink.fg,ink.bg);label+=std::strlen(label)+1;
        }
        if(error_!=Error::none)error_line(224);
        draw_button(button_spec(1,248,238,field_>=9),"BACK");
    }
    void paint_confirm(){
        heading(batch_==1?"MOVE MARKED TO TRASH?":batch_==2?"RESTORE FILES?":"DELETE FROM TRASH?");
        batch_totals(64);
        if(batch_==3)text(0,176,"IRREVERSIBLE",pal::danger);
        text(0,208,"CANCEL DEFAULT",pal::muted);
        draw_button(button_spec(0,248,118,field_==0,false,true),"CANCEL");draw_button(button_spec(122,248,118,field_==1,true,true),batch_==1?"MOVE":batch_==2?"RESTORE":"DELETE");}
    void paint_nav(){captions(nav_cells);draw_button(button_spec(1,208,238,field_==4),"BACK");buttons(strip("FIRST","-PAGE","+PAGE","LAST"));}
    // Search is an overlay on the F3 navigation stack. Leaving restores the
    // original file and observation, not a stale open FIL or cursor.
    void begin_search_editor(){
        if(hit_view_)return;
        saved_nav_=navigation_;saved_ordinal_=mode()==Mode::records?view_.selected().ordinal:0;saved_record_=mode()==Mode::records;
        saved_filter_=query_.ignore;saved_absolute_=absolute_;search_single_[0]=0;
        if(saved_record_)std::strcpy(search_single_,active_name_);else if(const auto* row=selected_file())std::strcpy(search_single_,row->key.name);
        query_.scope=saved_record_?sr::Scope::file:source_.picks.scope()==fac::Op::all?sr::Scope::all:sr::Scope::saved;search_error_=false;input_error_=nullptr;enter(Mode::search);
    }
    void search_editor(){navigation_=saved_nav_;enter(Mode::search);search_error_=false;input_error_=nullptr;}
    void end_search(){
        search_.stop(source_);const bool f=source_.close(),d=source_.scan_close();navigation_=saved_nav_;field_=0;touch_armed_=false;
        if(!f||!d){files_after_error(Error::close);return;}
        if(saved_record_){if(saved_filter_!=query_.ignore)saved_ordinal_=0;if(!source_.open(search_single_)||!open_view(saved_ordinal_)){files_after_error(Error::invalid);return;}std::strcpy(active_name_,search_single_);absolute_=saved_absolute_;analysis_sync();}
        set_dirty();
    }
    const char* filter_value(unsigned f)const{return f==13?query_.name:bound_text_[f-1];}
    const char* parse_search(unsigned f,std::string& s){
        if(s.size()!=std::strlen(s.c_str()))return "INVALID CHARACTERS";
        if(f==13){if(!sr::name_valid(s.c_str()))return "INVALID NAME";std::strcpy(query_.name,s.c_str());return nullptr;}
        if(s.size()>=sizeof bound_text_[0])return "VALUE TOO LONG";
        if(f<=10)for(auto& c:s)if(c==',')c='.';
        const auto e=sr::edit_bound<hm::ArchivePrefix::clock_valid>(query_,f,s.c_str(),*bound_text_[(f-1)^1u]!=0);
        if(e==sr::EditError::order)return "MIN > MAX";
        if(e==sr::EditError::range)return "VALUE OUT OF RANGE";
        if(e!=sr::EditError::none)return f>=11?"INVALID DATE / TIME":"INVALID NUMBER";
        std::strcpy(bound_text_[f-1],s.c_str());if(f<=10&&!*bound_text_[f-1]&&!*bound_text_[(f-1)^1u])query_.inverted&=~(1u<<((f-1)/2));return nullptr;
    }
    void edit_filter(unsigned f){
        if(f==19){rank_mode_=rank_mode_==4?0:rank_mode_+1;set_dirty();return;}
        if(f>0&&f<16){const unsigned row=catalog::filter_row(f-1),col=f-1-3u*row;if(col==2){
            if(*bound_text_[2*row]||*bound_text_[2*row+1])query_.inverted^=1u<<row;
            else query_.inverted&=~(1u<<row);
            set_dirty();return;
        }f-=row;}
        else if(f>=16)f-=5;
        edit_search(f);
    }
    void edit_search(unsigned f){
        if(!f){unsigned next=unsigned(query_.scope)+1;
            if(next==1&&!search_single_[0])++next;
            query_.scope=next>5||(next==5&&source_.picks.scope()==fac::Op::all)?sr::Scope::all:sr::Scope(next);
            input_error_=nullptr;search_error_=false;set_dirty();return;}
        if(free_heap()<heap_reserve+sizeof(AlphanumView)+1024){input_error_="RAM LOW";search_error_=true;set_dirty();return;}
        edit_text_.assign(filter_value(f));edit_row_=f;
        open_keyboard(f==13?35u:15u,f==13?ENTER_KEYBOARD_MODE_ALPHA:ENTER_KEYBOARD_MODE_DIGITS);
    }
    void reset_search(){const auto scope=query_.scope;query_={};query_.scope=scope;rank_mode_=0;std::memset(bound_text_,0,sizeof bound_text_);input_error_=nullptr;search_error_=false;set_dirty();}
    void start_search_page(uint64_t r,uint64_t f,unsigned desired){
        if(!query_.valid()||(mode()==Mode::search&&search_error_)){search_error_=true;set_dirty();return;}
        quality_page_=false;search_error_=false;result_row_=desired;
        if(!search_.begin(source_,query_,search_single_,r,f,rank_mode_!=0)){enter(Mode::search_results);result_row_=0;return;}
        enter(Mode::search_run);
    }
    unsigned result_used()const{if(search_.ranking())return search_.state()==ArchiveSearch::State::done?search_.ranks().size(rank_mode_?rank_mode_-1:0):0;return file_results_?search_.pages().file_used():search_.pages().record_used();}
    uint64_t result_first()const{if(search_.ranking())return 0;return file_results_?search_.pages().file_first():search_.pages().record_first();}
    uint64_t result_total()const{if(search_.ranking())return result_used();return file_results_?search_.pages().files():search_.pages().records();}
    void finish_search_page(){enter(Mode::search_results);const auto n=result_used();if(!n)result_row_=0;else if(result_row_>=n)result_row_=n-1;}
    void stop_search(){search_.stop(source_);finish_search_page();}
    void move_result(int32_t d){
        const unsigned used=result_used();if(!used||!d)return;
        const int64_t next=int64_t(result_row_)+d;
        if(next>=0&&next<used){result_row_=unsigned(next);return;}if(search_.ranking()){result_row_=next<0?0:used-1;return;}
        const uint64_t first=result_first(),total=result_total();uint64_t dest=first;unsigned desired=0;
        if(d>0){if(total-first<=used){result_row_=used-1;return;}dest=first+used;}
        else{if(!first){result_row_=0;return;}dest=first>sr::Pages::capacity?first-sr::Pages::capacity:0;desired=unsigned(first-dest-1);}
        start_search_page(file_results_?search_.pages().record_first():dest,file_results_?dest:search_.pages().file_first(),desired);
    }
    void find_rank(){
        if(!result_used()||result_row_>=result_used())return;
        const auto k=search_.ranks().row(rank_mode_-1,result_row_).khz;
        query_.freq={k,k,true};query_.inverted&=~1u;char b[9];hlog_freq(b,k);const char* s=b;while(*s==' ')++s;std::strcpy(bound_text_[0],s);std::strcpy(bound_text_[1],s);
        rank_mode_=0;file_results_=false;start_search_page(0,0,0);
    }
    const sr::Hit* selected_hit()const{if(result_row_>=result_used()||search_.ranking())return nullptr;return file_results_?&search_.pages().file(result_row_).first:&search_.pages().record(result_row_);}
    void open_result(){
        const auto* ptr=selected_hit();if(!ptr)return;const sr::Hit& hit=*ptr;search_error_=false;
        if(!source_.open(hit.name)||!open_view(hit.ordinal,&query_)||(hit.ordinal&&(view_.selected().ordinal!=hit.ordinal||view_.selected().physical!=hit.physical||std::memcmp(view_.selected().frame.bytes,hit.frame,48)))){
            (void)source_.close();search_error_=true;set_dirty();return;
        }
        hit_return_nav_=navigation_;hit_view_=true;absolute_=true;change_first_=0;change_count_=0;error_=Error::none;navigation_.reset();enter(hit.ordinal?Mode::records:Mode::info);
    }
    void back_from_hit(){hit_view_=false;navigation_=hit_return_nav_;field_=0;touch_armed_=false;if(!source_.close())search_error_=true;set_dirty();}
    const char* scope_label()const{
        return word(scopes,unsigned(query_.scope)+unsigned(query_.scope==sr::Scope::saved&&source_.picks.scope()!=fac::Op::only));
    }
    const char* rank_label()const{return word(ranks,rank_mode_);}
    void filter_cell(unsigned f,unsigned ui,int x,int y,unsigned w){
        const char* v=filter_value(f);const uint16_t bg=field_==ui?pal::selection:pal::background;
        rect(x,y,w,16,bg);const unsigned n=w/8;char preview[19];const char* show=*v?v:"OFF";
        if(std::strlen(show)>n){std::memcpy(preview,show,n-1);preview[n-1]='~';preview[n]=0;show=preview;}
        text(x,y,show,*v?pal::success:pal::muted,bg);
    }
    void date_cell(bool upper){
        const unsigned f=11+unsigned(upper);const int x=upper?120:0;const bool on=*filter_value(f);const auto v=upper?query_.rtc.hi:query_.rtc.lo;
        const uint16_t bg=field_==16+unsigned(upper)?pal::selection:pal::background;
        rect(x,144,120,32,bg);text(x,144,upper?"To":"From",pal::primary,bg);
        if(!on){text(x+32,144,"OFF",pal::muted,bg);return;}
        char s[18];hlog_stamp(s,key_stamp(v));s[8]=0;text(x+32,144,s,pal::success,bg);text(x+32,160,s+9,pal::time,bg);
    }
    void paint_search(){
        captions(search_cells);const auto ink=uc::row(field_==0);rect(0,16,240,16,ink.bg);text(0,16,"Scope:",pal::primary,ink.bg);text(96,16,scope_label(),pal::time,ink.bg);
        for(unsigned i=0;i<5;++i){const int y=48+int(i)*16;const unsigned f=1+3*i;filter_cell(1+2*i,f,64,y,80);filter_cell(2+2*i,f+1,144,y,72);
            const bool inv=query_.inverted&(1u<<i);const uint16_t bg=field_==f+2?pal::selection:pal::background;text(216,y,inv?"[X]":"[ ]",inv?pal::warning:pal::muted,bg);}
        date_cell(false);date_cell(true);
        filter_cell(13,18,96,176,144);
        const uint16_t bg=field_==19?pal::selection:pal::background;text(0,208,rank_label(),pal::time,bg);
        if(input_error_)text(0,224,input_error_,pal::danger);
        else if(query_.scope==sr::Scope::period&&!query_.rtc.enabled)text(0,224,"PERIOD NEEDS DATE",pal::warning);
        else if(field_>=16&&field_<=17)text(0,224,"YYYYMMDD[hhmmss]",pal::muted);
        else if(field_>0&&field_<16&&catalog::filter_col(field_-1)<2){const unsigned f=catalog::filter_bound(field_-1);text(0,224,*filter_value(f)?filter_value(f):"EMPTY = OFF",pal::muted);}
        else text(0,224,ignore_label(),pal::time);
        buttons(strip("BACK","RESET","START","IGNORE"));
    }
    void wide_number(int x,int y,uint64_t v,uint16_t color=pal::primary,uint16_t bg=pal::background){char b[21];unsigned i=20;b[i]=0;do{b[--i]=char('0'+v%10u);v/=10u;}while(v);text(x,y,b+i,color,bg);}
    __attribute__((noinline)) void progress_field(int y,const char* key,uint64_t v,uint16_t c=pal::primary){text(0,y,key,pal::muted);wide_number(80,y,v,c);}
    __attribute__((noinline)) void paint_metrics(bool summary){
        const auto& q=search_.quality();
        const char* label=metric_names;
        int y=summary?32:64;
        if(summary){
            heading("RESULT QUALITY");
            text(0,16,ignore_label(),pal::time);
        }
        for(unsigned i=0;i<(summary?11u:5u);++i,y+=16){
            text(0,y,label,pal::muted);
            wide_number(80,y,q.metric(i),i==2||i>=5?pal::warning:pal::primary);
            label+=std::strlen(label)+1;
        }
        if(!summary){
            const bool rank=search_.ranking();
            progress_field(144,rank?"RANK PASS":"HIT FILES",rank?search_.ranks().pass():search_.pages().files());
            progress_field(160,rank?"FREQ COUNT":"HIT RECS",rank?search_.ranks().distinct():search_.pages().records());
        }else if(query_.ignore!=fac::Filter::all)text(0,208,"UNKNOWN SKIPPED",pal::warning);
    }
    const char* ignore_label()const{return word(ignore_words,unsigned(query_.ignore));}
    void paint_search_run(){heading("SEARCH / RO");full_name(24,search_.current_name());paint_metrics(false);
        const auto n=search_.frames();if(n){const unsigned w=unsigned(uint64_t(search_.index())*240/n);rect(0,184,240,5,pal::panel);if(w)rect(0,184,int(w),5,pal::accent);}text(0,208,"CLOSED LOGS ONLY",pal::muted);text(0,224,search_.ranking()?"STOP CANCELS TOP":"STOP KEEPS VALID HITS",pal::muted);
        draw_button(button_spec(1,248,238,true),"STOP");}
    __attribute__((noinline)) void paint_rank(){
        heading(rank_label());text(0,16,"No",pal::accent);text(24,16,"MHz",pal::accent);text(96,16,rank_mode_==1?"dBFS":rank_mode_==2?"Frames":rank_mode_==3?"Files":"Records",pal::accent);
        const unsigned n=result_used();
        for(unsigned i=0;i<n;++i){const int y=32+i*16;const auto& r=search_.ranks().row(rank_mode_-1,i);if(!(dirty_bands_&(1u<<(i+2))))continue;const auto ink=uc::row(i==result_row_);rect(0,y,240,16,ink.bg);number(0,y,i+1,2,ink.fg,ink.bg);char f[9];hlog_freq(f,r.khz);text(16,y,f,pal::accent,ink.bg);
            if(rank_mode_==1){char db[7];hlog_db(db,r.peak);text(112,y,db,ink.fg,ink.bg);}
            else{const uint64_t v=rank_mode_==2?r.hits:rank_mode_==3?r.sessions:r.observations;wide_number(80,y,v,ink.fg,ink.bg);}}
        if(n){const auto& r=search_.ranks().row(rank_mode_-1,result_row_);text(0,192,rank_mode_==4?"Records":"Frames",pal::primary);wide_number(80,192,rank_mode_==4?r.observations:r.hits,pal::success);field_number(0,208,"Files",80,r.sessions,10);char db[7];hlog_db(db,r.peak);text(160,208,db,pal::success);text(208,208,"dBFS",pal::muted);}
    }
    void paint_results(){
        const bool rank=search_.ranking();
        if(quality_page_)paint_metrics(true);
        else if(rank)paint_rank();
        else paint_hits();
        const auto state=search_.state();
        const unsigned status=rank&&state!=ArchiveSearch::State::done?8:search_error_&&!rank?7:
            state==ArchiveSearch::State::stopped?6:state==ArchiveSearch::State::error?5:
            search_.quality().affected?4:search_.bad()?3:search_.quality().stopped?2:unsigned(rank);
        text(0,224,word(status_words,status),status==7?pal::danger:status>=3?pal::warning:status==1?pal::success:pal::muted);
        if(quality_page_){draw_button(button_spec(1,248,238,true),"BACK");return;}
        buttons(rank?strip("BACK","MODE","FIND","INFO"):file_results_?strip("BACK","RECS","OPEN","INFO"):strip("BACK","FILES","OPEN","INFO"));
    }
    __attribute__((noinline)) void paint_hits(){
        heading(file_results_?"FILES":"RECORDS");
        const unsigned used=result_used();const uint64_t total=result_total();
        if(total<=999999u)count(used?uint32_t(result_first())+result_row_+1:0,uint32_t(total));
        if(file_results_){text(0,16,"NAME",pal::muted);text(176,16,"MATCHES",pal::muted);}else record_head("~TIME",true);
        for(unsigned i=0;i<used;++i){if(!(dirty_bands_&(1u<<(i+2))))continue;const int y=32+int(i)*16;const auto ink=uc::row(i==result_row_);
            if(file_results_){const auto& f=search_.pages().file(i);char leaf[21];std::memset(leaf,' ',20);leaf[20]=0;const char* stem=f.first.name+7;const size_t n=std::strlen(stem)-4;std::memcpy(leaf,stem,n>19?19:n);if(n>19)leaf[19]='~';text(0,y,leaf,ink.fg,ink.bg);number(160,y,f.matches,10,ink.fg,ink.bg);}
            else hit_detail(y,search_.pages().record(i),i==result_row_);}
        if(const auto* h=selected_hit()){
            full_name(176,h->name);
            if(h->ordinal)hit_detail(208,*h,true);
        }else text(0,176,"NO PAGE MATCHES",pal::warning);
        if(total>999999u)wide_number(80,0,total,pal::primary,pal::panel);
    }
    void hit_detail(int y,const sr::Hit& h,bool sel){
        hm::ArchiveFrame f{};std::memcpy(f.bytes,h.frame,48);
        if(y==208&&!file_results_){signal_detail(f);return;}
        char t[10];record_clock(t,h.rtc);render_record(unsigned(y)|(unsigned(sel)<<9),f,t);
    }
    Mode touch_mode_=Mode::files;Error error_=Error::none;bool absolute_=1,touch_armed_=0;
    bool quality_page_=false;
    bool saved_record_=0,saved_absolute_=1,hit_view_=0,file_results_=1,search_error_=0;
    catalog::Sort sort_=catalog::Sort::newest;
    // Non-owning aliases point only to this Page's own storage. They are
    // bound here for Thumb short offsets and never used before construction.
    Page(const Page&)=delete;
    Page& operator=(const Page&)=delete;
    sr::Query& query_=storage_query_;
    an::Cache& analysis_=storage_analysis_;
    ArchiveSearch& search_=storage_search_;
    ArchiveCatalog& archive_=storage_archive_;
    HlogViewport<HlogSource>& view_=storage_view_;
    HlogSource& source_=storage_source_;
    // Place hot page controls before the SD and analysis workspaces.
    unsigned file_row_=0,field_=0,touch_field_=0;
    unsigned edit_row_=0,result_row_=0,rank_mode_=0;
    unsigned analysis_state_=0,analysis_mode_=0;
    NavigationView& nav_;
    Painter* paint_target_=nullptr;Coord paint_x_=0,paint_y_=0;
    uint32_t dirty_bands_=all_bands;
    uint32_t change_first_=0;unsigned change_count_=0;
    const char* input_error_=nullptr;
    uint32_t saved_ordinal_=0,analysis_index_=0,origin_key_=0;
    catalog::Navigation navigation_;
    unsigned paint_first_=0,paint_row_=0,paint_field_=0,paint_status_=0;
    Mode paint_mode_=Mode::count;bool force_=true;
    uint32_t batch_count_=0;
    uint64_t batch_bytes_=0;
    unsigned batch_=0;
    fac::Filter saved_filter_=fac::Filter::all;
    sr::Query storage_query_;
    catalog::Navigation saved_nav_,hit_return_nav_;
    std::string edit_text_;
    // Set by begin_rename, open_log and begin_search_editor before first use.
    char action_name_[HlogSource::name_capacity],active_name_[48],search_single_[48],bound_text_[12][16]{};
    unsigned page_count_=0;char page_names_[HlogSource::list_capacity][HlogSource::name_capacity];hm::ArchiveFrame changes_[8];
    HlogSource storage_source_;HlogViewport<HlogSource> storage_view_;ArchiveCatalog storage_archive_;
    ArchiveSearch storage_search_;an::Cache storage_analysis_;hm::ArchiveReader analysis_reader_;
    // The frame callback is destroyed before all state it references.
    MessageHandlerRegistration search_handler_{Message::ID::DisplayFrameSync,[this](Message*){search_tick();}};
};
class HlogView final:public View {
public:explicit HlogView(NavigationView& nav):page_(nav){add_children({&page_});page_.begin();}
    static void operator delete(void* p) noexcept{if(p)chHeapFree(p);}
    std::string title()const override{return "n-HLOG FAC-02.1";}void focus()override{page_.focus();}
    void paint(Painter&) override{page_.invalidate();}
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
#if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
extern "C" {
__attribute__((section(".external_app.app_neptun_ui_lab.application_information"),used))
application_information_t _application_information_neptun_ui_lab={
(uint8_t*)0,ui::external_app::neptun_ui_lab::initialize_app,CURRENT_HEADER_VERSION,VERSION_MD5,"n-HLOG",
{0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},ui::Color::cyan().v,app_location_t::UTILITIES,-1,{0,0,0,0},0};
}
