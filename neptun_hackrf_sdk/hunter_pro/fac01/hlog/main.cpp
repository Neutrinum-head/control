// SPDX-License-Identifier: GPL-2.0-or-later
// HLOG F4.1: bounded analytics, region redraw and visible FIND.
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
#include "hlog_analysis.hpp"
#include "event_m0.hpp"
#include <cstring>
#include <new>
namespace ui::external_app::neptun_ui_lab {
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fac_labels")))
static const char scope_labels[]="ALL FILES\0EXCLUDE MARKED\0ONLY MARKED\0CLEAR MARKS\0MOVE MARKED TO TRASH\0RESTORE TRASH\0MARK PAGE\0MARK ALL FILES\0INVERT MARKS";
namespace uc=neptun::ui_common;
namespace pal=uc::dark;
namespace an=neptun::analysis;
using Mode=catalog::Screen;
// Explicit app-owned, read-only placement: embedded NULs prevent normal string pooling.
// CI52 rejected anonymous .rodata; retain the qualified linker/placement checks.
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.number_scripts"))) static const char info_number_script[]="\000\221\033STEP kHz\0" "\360\222\043MRG kHz\0" "\200\030\061LNA\0" "\210\031\071VGA\0" "\220\032\051THR\0";
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.number_scripts"))) static const char history_number_script[]="\240\054\025FIFO\0" "\260\256\034STORE\0" "\240\060\045DET\0" "\260\262\054STOP\0";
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
        else if(delta>0)field_=field_==max_field()?0:field_+1;
        else field_=field_?field_-1:max_field();
        set_dirty();return true;
    }
    bool on_touch(TouchEvent t) override{
        const int x=t.point.x()-screen_rect().left(),y=t.point.y()-screen_rect().top();
        const bool inside=x>=0&&x<240&&y>=0&&y<280;
        const Mode m=mode();
        const unsigned action=inside&&m==Mode::tools&&y>=80&&y<224?4u+unsigned(y-80)/16u:inside&&y>=248?(m==Mode::confirm?unsigned(x>=120):m==Mode::search_run?0u:action_start()+unsigned(x)/(60)):(inside&&m==Mode::record_nav&&y>=208&&y<240?4u:inside&&m==Mode::search?search_touch(x,y):UINT32_MAX);
        if(t.type==TouchEvent::Type::End){const bool run=touch_armed_&&m==touch_mode_&&action==touch_field_&&field_==action;touch_armed_=false;if(run)activate();return true;}
        if(t.type==TouchEvent::Type::Move){if(m!=touch_mode_||action!=touch_field_)touch_armed_=false;return true;}
        touch_armed_=false;if(!inside)return false;focus();
        if(action!=UINT32_MAX){if(action>max_field())return true;field_=action;touch_mode_=m;touch_field_=field_;touch_armed_=true;set_dirty();return true;}
        if(m==Mode::confirm)return true;
        if(m==Mode::search_results&&y>=32&&y<(search_.ranking()?192:176)){const unsigned n=unsigned(y-32)/16;if(n<result_used()){field_=0;result_row_=n;}}
        else if(m==Mode::files&&y>=16&&y<160){const unsigned n=unsigned(y-16)/16;if(n<archive_.page().count()){field_=0;file_row_=n;}}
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
        unsigned direct=0,top=32;if(m==Mode::files){direct=archive_.page().count();top=16;}else if(m==Mode::records)direct=view_.count();else if(m==Mode::history)direct=change_count_;else if(m==Mode::search_results)direct=result_used();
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
    enum class Error:uint8_t{none,directory,invalid,read,close,rename,remove,ram};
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
        uint32_t first=0,sel=0,count=0;unsigned variant=0;
        if(m==Mode::files){const auto& a=archive_.page();first=a.first();count=a.count();sel=file_row_;variant=unsigned(sort_);}
        else if(m==Mode::records){first=view_.first();count=view_.count();sel=view_.selected().ordinal-first;variant=unsigned(absolute_)|unsigned(hit_view_)<<1;}
        else if(m==Mode::search_results){first=uint32_t(result_first());count=result_used();sel=result_row_;variant=search_.ranking()?rank_mode_+2:unsigned(file_results_);}
        else if(m==Mode::history){first=change_first_;count=change_count_;}
        const bool full=force_||m!=paint_mode_;force_=false;
        if(m==Mode::search_run){const auto mask=full?all_bands:0x3ffeu|(field_!=paint_field_?buttons_bands:0u);paint_mode_=m;paint_field_=field_;return mask;}
        uint32_t mask=all_bands;
        if(!full&&(m==Mode::files||m==Mode::records||m==Mode::search_results||m==Mode::history)){
            const unsigned top=m==Mode::files?1:2;
            const unsigned capacity=m==Mode::records?11:m==Mode::history?8:m==Mode::search_results&&search_.ranking()?10:9;
            const uint32_t list=((1u<<capacity)-1)<<top;
            mask=0;
            if(first!=paint_first_||count!=paint_count_||variant!=paint_variant_||paint_generation_!=generation_)mask|=list|1u|(m==Mode::files?0x7c00u:m==Mode::records?0xe002u:m==Mode::history?0x7c02u:0x7802u);
            else if(sel!=paint_sel_){if(sel<capacity)mask|=1u<<(top+sel);if(paint_sel_<capacity)mask|=1u<<(top+paint_sel_);mask|=1u|(m==Mode::files?0x7800u:m==Mode::records?0x6000u:0x7800u);}
            if(variant!=paint_variant_&&(m==Mode::records||m==Mode::search_results))mask|=buttons_bands;
            if(field_!=paint_field_){mask|=buttons_bands|1u;if(m==Mode::files&&sel<capacity)mask|=1u<<(top+sel);if(m==Mode::records)mask|=0x6000u;}
            if(m==Mode::records&&(analysis_mode_!=paint_analysis_mode_||analysis_state_!=paint_analysis_state_))mask|=1u<<14;
            if(error_!=paint_error_||search_error_!=paint_search_error_)mask|=1u<<14;
        }
        paint_mode_=m;paint_first_=first;paint_count_=count;paint_sel_=sel;paint_variant_=variant;paint_field_=field_;paint_generation_=generation_;paint_analysis_mode_=analysis_mode_;paint_analysis_state_=analysis_state_;paint_error_=error_;paint_search_error_=search_error_;
        return mask;
    }
    void enter(Mode m){(void)navigation_.enter(m);field_=0;touch_armed_=false;if(m==Mode::records)analysis_sync();set_dirty();}
    void back(){if(mode()==Mode::search_run){stop_search();return;}if(mode()==Mode::search_results){search_editor();return;}if(mode()==Mode::search){end_search();return;}if(hit_view_&&navigation_.depth()<=2){back_from_hit();return;}if(!navigation_.back()){nav_.pop();return;}field_=0;touch_armed_=false;if(mode()==Mode::files&&!source_.close())error_=Error::close;if(mode()==Mode::records)analysis_sync();set_dirty();}
    void files_after_error(Error e){if(hit_view_){back_from_hit();search_error_=true;return;}error_=e;navigation_.reset();field_=0;if(!source_.close())error_=Error::close;set_dirty();}
    const ArchiveRow* selected_file()const{return file_row_<archive_.page().count()?&archive_.page().row(file_row_):nullptr;}
    void reload_catalog(catalog::Side side=catalog::Side::all,const catalog::CatalogKey* anchor=nullptr,bool last=false){
        navigation_.reset();field_=0;file_row_=0;error_=Error::none;++generation_;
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
    __attribute__((noinline)) bool open_view(uint32_t ordinal=0){analysis_state_=0;if(!view_.open(source_,ordinal,&analysis_,query_.ignore))return false;refresh_origin();analysis_state_=2;return true;}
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
        catalog::CatalogKey key{};if(!archive_.key_for(source_,name,key)){files_after_error(Error::close);return;}
        reload_catalog(catalog::Side::at_or_after,&key);
    }
    void begin_delete(){batch_=0;const auto* row=selected_file();if(!row)return;std::strcpy(action_name_,row->key.name);delete_key_=row->key;delete_preview_=row->preview;enter(Mode::confirm);}
    uint32_t batch_count_=0;
    uint64_t batch_bytes_=0;
    unsigned batch_=0;
    void tools_action(){
        if(!field_){back();return;}
        if(field_==1){begin_rename();return;}
        if(field_==2){begin_delete();return;}
        auto& set=source_.picks;
        bool ok=false;
        if(field_==3){
            if(const auto* row=selected_file())ok=set.toggle(source_,row->key.name);
        }else if(field_<=6)ok=set.apply(source_,fac::Op(unsigned(fac::Op::all)+field_-4));
        else if(field_==7)ok=set.clear(source_);
        else if(field_==10){
            const auto& page=archive_.page();ok=true;
            for(unsigned i=0;ok&&i<page.count();++i)ok=set.toggle(source_,page.row(i).key.name,true);
        }else if(field_>=11)ok=set.mark_all(source_,field_==12);
        else{
            batch_=field_==8?1:2;
            ok=set.batch(source_,batch_==2,false,batch_count_,batch_bytes_);
            if(ok&&batch_count_){enter(Mode::confirm);return;}
        }
        if(ok)ok=set.batch(source_,false,false,batch_count_,batch_bytes_);
        error_=ok?Error::none:Error::invalid;set_dirty();
    }
    void confirm_delete(){const bool yes=field_==1;back();if(!yes)return;
        if(batch_){
            const bool ok=source_.picks.batch(source_,batch_==2,true,batch_count_,batch_bytes_);
            batch_=0;reload_catalog();if(!ok)error_=Error::remove;return;
        }
        if(!source_.delete_log(action_name_)){error_=Error::remove;set_dirty();return;}
        reload_catalog(catalog::Side::at_or_after,&delete_key_);
        if(!archive_.page().count()&&archive_.page().total())reload_catalog();
    }
    void activate(){
        const Mode m=mode();
        if(m==Mode::search){if(field_==23){query_.ignore=fac::Filter((unsigned(query_.ignore)+1)%3);set_dirty();}else if(field_<20)edit_filter(field_);else if(field_==20)end_search();else if(field_==21)reset_search();else if(field_==22){file_results_=true;start_search_page(0,0,0);}return;}
        if(m==Mode::search_run){stop_search();return;}
        if(m==Mode::search_results){if(field_==1)search_editor();else if(search_.ranking()){if(field_==2){rank_mode_=rank_mode_==4?1:rank_mode_+1;result_row_=0;set_dirty();}else if(field_==0||field_==3)find_rank();}else if(field_==0||field_==3)open_result();else if(field_==2){file_results_=!file_results_;result_row_=0;set_dirty();}return;}
        if((m==Mode::files&&field_==4)||(m==Mode::records&&!hit_view_&&field_==6)){begin_search_editor();return;}
        if(m==Mode::confirm){confirm_delete();return;}
        if(m==Mode::files){if(field_<=1)open_log();else if(field_==2)toggle_sort();else if(field_==3){
            if(!source_.picks.begin(source_)||!source_.picks.batch(source_,false,false,batch_count_,batch_bytes_))error_=Error::invalid;
            enter(Mode::tools);
        }return;}
        if(m==Mode::tools){tools_action();return;}
        if(m==Mode::record_nav){if(field_==4)back();else record_nav(field_);return;}
        if(m==Mode::records){if(field_<=1)cycle_analysis(true);else if(field_==2)enter(Mode::record_nav);else if(field_==3)back();else if(field_==4)enter(Mode::info);else if(field_==5)absolute_=!absolute_;}
        else if(m==Mode::info){if(field_==0)back();else if(field_==1)enter(Mode::records);else if(field_==2){enter(Mode::history);load_changes(change_first_);}}
        else if(m==Mode::history){if(field_==0)move_change(1);else if(field_==1)back();else if(field_==2)enter(Mode::info);else if(field_==3)enter(Mode::records);}
        set_dirty();
    }
    void load_changes(uint32_t first){error_=Error::none;change_count_=0;change_first_=first;uint32_t seen=0;hm::ArchiveFrame f{};
        for(uint32_t i=3;i<view_.info().frames-1;++i){if(!source_.read_at(i,f)){error_=Error::read;break;}if((hm::ArchiveEntry::get(f.bytes)&255)!=hm::ArchiveFrame::live_settings)continue;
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
    __attribute__((noinline)) void bool_field(uint32_t layout,const char* key,bool value){
        const unsigned y=((layout>>10)&31u)*16u;draw_text(xy((layout&31u)*8u,y),key,colors(pal::muted,pal::background));
        draw_text(xy(((layout>>5)&31u)*8u,y),value?"ON":"OFF",colors(value||!(layout&32768u)?pal::primary:pal::muted,pal::background));
    }
    __attribute__((always_inline)) void field_bool(int x,int y,const char* key,int vx,bool value,bool dim_off=false){bool_field(unsigned(x/8)|(unsigned(vx/8)<<5)|(unsigned(y/16)<<10)|(unsigned(dim_off)<<15),key,value);}
    static constexpr uint32_t button_spec(unsigned x,unsigned y,unsigned w,bool focus,bool destructive=false,bool align=false){return x|(y<<8)|(w<<17)|(unsigned(focus)<<25)|(unsigned(destructive)<<26)|(unsigned(align)<<27);}
    __attribute__((noinline)) void draw_button(uint32_t spec,const char* label){
        if(!*label)return;
        const int x=spec&255u,y=(spec>>8)&511u,w=(spec>>17)&255u;const bool active=spec&(1u<<25),destructive=spec&(1u<<26);
        const auto ink=uc::button(active,destructive);rect(x,y,w,32,ink.bg);if(active)rect(x,y,w,2,destructive?pal::danger:pal::accent);
        int dx=(w-int(std::strlen(label))*8)/2;if(spec&(1u<<27))dx&=~7;text(x+dx,y+8,label,ink.fg,ink.bg);
    }
    void button(unsigned i,const char* label){const unsigned w=60;draw_button(button_spec(i*w+1,248,w-2,field_==action_start()+i),label);}
    void buttons(const char* a,const char* b,const char* c,const char* d){button(0,a);button(1,b);button(2,c);button(3,d);}
    void heading(const char* label){group(0,label);}
    void count(uint32_t current,uint32_t total){char s[22];const unsigned n=uc::counter(s,current,total);text(240-int(n*8),0,s,pal::primary,pal::panel);}
    void group(int y,const char* label){rect(0,y,240,16,pal::panel);text(0,y,label,pal::accent,pal::panel);}
    __attribute__((noinline)) void draw_label(uint32_t layout,const char* key,const char* val){const unsigned y=((layout>>5)&31u)*16u;draw_text(xy(0,y),key,colors(pal::muted,pal::background));draw_text(xy((layout&31u)*8u,y),val,colors(uint16_t(layout>>10),pal::background));}
    __attribute__((always_inline)) void label(int y,const char* key,const char* val,int x=64,uint16_t c=pal::primary){draw_label(unsigned(x/8)|(unsigned(y/16)<<5)|(uint32_t(c)<<10),key,val);}
    void duration_line(int y,const char* key,uint32_t ms){char s[15];uc::duration(s,ms);label(y,key,s,104,pal::time);}
    void error_line(int y){const char* s="";if(error_==Error::directory)s="DIRECTORY ERROR";else if(error_==Error::invalid)s="INVALID / INCOMPLETE NHJ";else if(error_==Error::read)s="READ / CRC ERROR";else if(error_==Error::close)s="CLOSE ERROR";else if(error_==Error::rename)s="RENAME FAILED / EXISTS";else if(error_==Error::remove)s="DELETE FAILED";else if(error_==Error::ram)s="RAM LOW: KEYBOARD";text(0,y,s,pal::danger);}
    void preview_lines(const HlogPreview& v,int y){if(!v.valid){text(0,y,"NO VALID SUMMARY",pal::warning);return;}char t[18];hlog_stamp(t,v.start);label(y,"START",t,64,pal::time);hlog_stamp(t,v.end);label(y+16,"~END",t,64,pal::time);field_number(0,y+32,"RECORDS",72,v.observations,10);duration_line(y+48,"DURATION",v.duration);}
    void file_leaf(int y,const ArchiveRow& row,bool sel){const auto ink=uc::row(sel);
        const char* stem=row.key.name+7;const size_t n=std::strlen(stem)-4;char line[31];std::memset(line,' ',30);line[30]=0;char* leaf=line+1;
        bool canonical_name=false;
        if(n==18&&stem[8]=='_'&&stem[15]=='_'&&row.key.rtc){char canonical[16];uc::fixed_digits(canonical,8,row.key.date);canonical[8]='_';uc::fixed_digits(canonical+9,6,row.key.time);canonical[15]=0;
            if(!std::memcmp(stem,canonical,15)&&stem[16]>='0'&&stem[16]<='9'&&stem[17]>='0'&&stem[17]<='9'){
                char date[18];hlog_stamp(date,row.preview.start);std::memcpy(leaf,date,17);leaf[17]=' ';leaf[18]='#';leaf[19]=stem[16];leaf[20]=stem[17];canonical_name=true;}}
        if(!canonical_name){const unsigned keep=n>27?26:unsigned(n);std::memcpy(leaf,stem,keep);if(n>27)leaf[26]='~';}
        text(0,y,line,ink.fg,ink.bg);if(sel&&field_==0)rect(0,y,2,16,pal::accent);
    }
    void paint_files(){const auto& page=archive_.page();heading("ARCHIVE");count(page.count()?page.first()+file_row_+1:0,page.total());
        for(unsigned i=0;i<page.count();++i)if(dirty_bands_&(1u<<(i+1)))file_leaf(16+int(i)*16,page.row(i),i==file_row_);
        if(page.total()>page.count()){const auto thumb=uc::scroll_thumb(page.first(),page.count(),page.total(),144);rect(236,16,4,144,pal::panel);rect(236,16+int(thumb.offset),4,int(thumb.length),pal::muted);}
        rect(0,160,240,1,pal::divider);text(0,160,"PREVIEW - UNVERIFIED",pal::warning);text(216,160,sort_==catalog::Sort::newest?"NEW":"OLD",pal::muted);
        const auto* row=selected_file();if(row)preview_lines(row->preview,176);else text(0,176,"NO NHJ FILES",pal::muted);
        if(error_!=Error::none){rect(0,224,240,16,pal::background);error_line(224);}buttons("OPEN","SORT","TOOLS","FIND");
    }
    void refresh_origin(){const auto& i=view_.info();origin_key_=i.has_origin?validated_origin_key(i.origin):0;}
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
            if(obs&&fac::accepts(query_.ignore,o.reserved))hm::collect_analysis(analysis_,f,o,true);
            ++analysis_index_;
        }
        if(analysis_index_==n){analysis_state_=analysis_reader_.complete()&&analysis_reader_.observations()==view_.info().footer.word(0)?2:3;set_dirty();}
    }
    void analytic_time(int x,uint32_t ms){char t[10];record_clock(t,observation_stamp(ms));text(x,224,t+1,pal::time,pal::panel);}
    __attribute__((noinline)) void panel_db(uint32_t pos,int32_t v,uint16_t c){char db[7];hlog_db(db,v);draw_text(pos,db,colors(c,pal::panel));}
    void paint_analysis(){
        const auto& f=view_.selected().frame;const int32_t level=hm::ArchiveEntry::signed32(f.word(5)),bg=hm::ArchiveEntry::signed32(f.word(6));const int32_t d=an::saturated_delta(level,bg);
        rect(0,208,240,32,pal::panel);text(0,208,"Background:",pal::muted,pal::panel);panel_db(xy(88,208),bg,pal::primary);text(144,208,"Delta:",pal::muted,pal::panel);panel_db(xy(192,208),d,pal::success);
        if(analysis_state_!=2){text(0,224,analysis_state_==3?"Not available":"Analyzing...",pal::muted,pal::panel);return;}
        const auto* a=analysis_.find(f.word(0));if(!a||!a->count){text(0,224,"Not available",pal::muted,pal::panel);return;}
        if(analysis_mode_==0){if(!analysis_.counts_valid()){text(0,224,"Occurrences: Not available",pal::muted,pal::panel);return;}char v[31];std::memcpy(v,"Occurrences:",12);unsigned n=12+uc::write_uint(v+12,a->count);const unsigned rank=analysis_.rank(*a);if(rank&&n+6+uc::decimal_digits(rank)<=30){std::memcpy(v+n," Rank:",6);n+=6+uc::write_uint(v+n+6,rank);}else if(!rank&&n+10<=30){std::memcpy(v+n," Rank: N/A",10);n+=10;}v[n]=0;text(0,224,v,pal::time,pal::panel);}
        else if(analysis_mode_==1){text(0,224,"Max level",pal::muted,pal::panel);panel_db(xy(72,224),a->peak,pal::primary);text(120,224,"Max delta",pal::muted,pal::panel);panel_db(xy(192,224),a->delta,pal::success);}
        else if(analysis_mode_==2){text(0,224,"~First:",pal::muted,pal::panel);analytic_time(56,a->first);text(120,224,"~Last:",pal::muted,pal::panel);analytic_time(168,a->last);}
        else if(analysis_mode_==3){char t[15];uc::duration(t,a->last-a->first,false);text(0,224,"Time span:",pal::muted,pal::panel);text(80,224,t,pal::time,pal::panel);}
        else{const unsigned ignored=f.word(7)>>16;text(0,224,ignored==2?"Ignored at event: YES":ignored==1?"Ignored at event: NO":"Ignored at event: UNKNOWN",ignored==2?pal::warning:pal::muted,pal::panel);}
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
        if(!view_.count())text(0,32,"NO OBSERVATIONS",pal::warning);
        for(unsigned j=0;j<view_.count();++j){if(!(dirty_bands_&(1u<<(j+2))))continue;const auto& row=view_.row(j);const auto& f=row.frame;const int y=32+j*16;const bool sel=row.ordinal==view_.selected().ordinal;
            char t[10];if(absolute_)record_clock(t,observation_stamp(f.word(1)));else hlog_time(t,f.word(1));
            render_record(unsigned(y)|(unsigned(sel)<<9),f,t);}
        if(view_.selected().ordinal)paint_analysis();
        const auto thumb=uc::scroll_thumb(view_.first()?view_.first()-1:0,view_.count(),view_.info().observations,240);rect(0,241,240,3,pal::panel);if(thumb.length)rect(int(thumb.offset),241,int(thumb.length),3,pal::accent);
        buttons("BACK","INFO","TIME",hit_view_?"":"FIND");
    }
    void paint_info(){heading("SCAN INFO / NHJ v4");const auto& i=view_.info();const auto& h=i.header;const auto& c=i.context;
        char f[9],stamp[18];hlog_stamp(stamp,{c.word(0),c.word(1)});label(16,"START",stamp,64,pal::time);group(32,"FREQUENCY / MHz");hlog_freq(f,h.word(1));text(0,48,f,pal::accent);text(80,48,"TO",pal::muted);hlog_freq(f,h.word(2));text(112,48,f,pal::accent);
        group(80,"RF SETTINGS / dB");frame_numbers(h,info_number_script,5);
        field_bool(0,112,"AMP",32,bool(h.word(8)&1));field_number(64,112,"ATT",96,h.word(8)>>1&127,3);field_bool(136,112,"BG",168,bool(h.word(8)&256));
        group(128,"CONFIG / U1-U3 MHz");field_bool(0,144,"FM",24,bool(c.word(3)&1),true);field_bool(56,144,"GSM",88,bool(c.word(3)&2),true);field_bool(120,144,"W24",152,bool(c.word(3)&4),true);field_bool(184,144,"W58",216,bool(c.word(3)&8),true);
        label(160,"SOUND",c.word(4)==0?"OFF":c.word(4)==1?"BEEP":"TWO-TONE",56);field_number(144,160,"IGN",176,c.word(6),3);
        for(unsigned j=0;j<3;++j){const int y=176+j*16;char name[]="U1";name[1]=char('1'+j);const bool on=c.word(5)&(1u<<j);text(0,y,name,pal::muted);text(24,y,on?"ON":"OFF",on?pal::primary:pal::muted);hlog_freq(f,i.ranges.word(j*2));text(56,y,f,on?pal::accent:pal::muted);hlog_freq(f,i.ranges.word(j*2+1));text(144,y,f,on?pal::accent:pal::muted);}
        field_number(0,224,"CHANGES",72,i.settings_changes,8);field_number(144,224,"STOP",184,i.footer.word(5),7);buttons("BACK","VIEW","CHG","");
    }
    void paint_history(){heading("SETTINGS HISTORY");const auto& f=view_.info().footer;
        if(!change_count_){text(0,32,error_==Error::none?"NO SETTINGS CHANGES":"HISTORY READ FAILED",error_==Error::none?pal::muted:pal::danger);group(64,"SESSION SUMMARY");duration_line(80,"DURATION",f.word(1));field_number(0,96,"RECORDS",72,view_.info().observations,10);}
        else{text(0,16,"EPOCH",pal::muted);text(88,16,"LNA VGA THR",pal::muted);text(184,16,"SEQ",pal::muted);
            for(unsigned i=0;i<change_count_;++i){if(!(dirty_bands_&(1u<<(i+2))))continue;const auto& a=changes_[i];char row[31];std::memset(row,' ',30);row[30]=0;hlog_unsigned(row,10,a.word(1));for(unsigned j=0;j<3;++j)hlog_unsigned(row+11+j*4,3,a.word(j+2));hlog_unsigned(row+23,7,a.word(0));text(0,32+i*16,row);}}
        text(0,160,"CHG",pal::muted);char c[22];uc::counter(c,change_count_?change_first_+1:0,view_.info().settings_changes);text(40,160,c);frame_numbers(f,history_number_script,4);if(change_count_)duration_line(208,"DURATION",f.word(1));if(error_!=Error::none)error_line(224);else text(0,224,"EPOCH ONLY / NO RTC",pal::muted);buttons("BACK","INFO","VIEW","");
    }
    void full_name(int y,const char* name){char line[31]{};const size_t n=std::strlen(name);std::memcpy(line,name,n>30?30:n);text(0,y,line,pal::time);if(n>30)text(0,y+16,name+30,pal::time);}
    __attribute__((noinline)) void tool_preview(const char* name,const HlogPreview& preview){full_name(32,name);text(0,64,"PREVIEW - UNVERIFIED",pal::warning);preview_lines(preview,80);}
    void paint_tools(){
        heading("FILE TOOLS");
        if(const auto* row=selected_file())full_name(16,row->key.name);
        field_number(0,48,"MARKED",64,batch_count_,9);
        const auto scope=source_.picks.scope();
        text(152,48,!source_.picks.valid()?"ERROR":scope==fac::Op::all?"ALL":scope==fac::Op::only?"ONLY":"EXCLUDE",pal::warning);
        text(0,64,"BYTES",pal::muted);wide_number(64,64,batch_bytes_);
        const char* label=scope_labels;
        for(unsigned i=0;i<9;++i){
            const auto ink=uc::row(field_==i+4);
            const int y=80+int(i)*16;
            rect(0,y,240,16,ink.bg);
            text(8,y,label,ink.fg,ink.bg);label+=std::strlen(label)+1;
        }
        if(error_!=Error::none)error_line(224);
        buttons("BACK","REN","DEL","MARK");
    }
    void paint_confirm(){
        if(batch_){
            heading(batch_==1?"MOVE MARKED TO TRASH?":"RESTORE FILES?");
            progress_field(64,"FILES",batch_count_,pal::time);
            progress_field(96,"BYTES",batch_bytes_,pal::time);
        }else{heading("DELETE SELECTED NHJ?");tool_preview(action_name_,delete_preview_);text(0,176,"THIS CANNOT BE UNDONE",pal::danger);}text(0,208,"CANCEL IS DEFAULT",pal::muted);
        draw_button(button_spec(0,248,118,field_==0,false,true),"CANCEL");draw_button(button_spec(122,248,118,field_==1,true,true),batch_==1?"MOVE":batch_==2?"RESTORE":"DELETE");}
    void paint_nav(){heading("RECORD NAVIGATION");text(0,32,"FIRST: START OF LOG",pal::primary);text(0,64,"-PAGE: 11 RECORDS BACK",pal::primary);text(0,96,"+PAGE: 11 RECORDS NEXT",pal::primary);text(0,128,"LAST: END OF LOG",pal::primary);text(0,176,"BACK KEY: CANCEL",pal::muted);text(0,192,"BACKGROUND / DELTA",pal::muted);draw_button(button_spec(1,208,238,field_==4),"BACK");buttons("FIRST","-PAGE","+PAGE","LAST");}
    // Search is an overlay on the F3 navigation stack. Leaving restores the
    // original file and observation, not a stale open FIL or cursor.
    fac::Filter saved_filter_=fac::Filter::all;
    void begin_search_editor(){
        if(hit_view_)return;
        saved_nav_=navigation_;saved_ordinal_=mode()==Mode::records?view_.selected().ordinal:0;saved_record_=mode()==Mode::records;
        saved_filter_=query_.ignore;saved_absolute_=absolute_;search_single_[0]=0;
        if(saved_record_)std::strcpy(search_single_,active_name_);else if(const auto* row=selected_file())std::strcpy(search_single_,row->key.name);
        query_.scope=saved_record_?sr::Scope::file:sr::Scope::all;search_error_=false;input_error_=nullptr;enter(Mode::search);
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
        if(f==13){if(!sr::name_valid(s.c_str()))return "INVALID FILE NAME";std::strcpy(query_.name,s.c_str());return nullptr;}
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
        if(!f){if(query_.scope==sr::Scope::all)query_.scope=search_single_[0]?sr::Scope::file:sr::Scope::period;else if(query_.scope==sr::Scope::file)query_.scope=sr::Scope::period;else query_.scope=sr::Scope::all;input_error_=nullptr;search_error_=false;set_dirty();return;}
        if(free_heap()<heap_reserve+sizeof(AlphanumView)+1024){input_error_="RAM LOW";search_error_=true;set_dirty();return;}
        edit_text_.assign(filter_value(f));edit_row_=f;
        open_keyboard(f==13?35u:15u,f==13?ENTER_KEYBOARD_MODE_ALPHA:ENTER_KEYBOARD_MODE_DIGITS);
    }
    void reset_search(){const auto scope=query_.scope;query_={};query_.scope=scope;rank_mode_=0;std::memset(bound_text_,0,sizeof bound_text_);input_error_=nullptr;search_error_=false;set_dirty();}
    void start_search_page(uint64_t r,uint64_t f,unsigned desired){
        if(!query_.valid()||(mode()==Mode::search&&search_error_)){search_error_=true;set_dirty();return;}
        search_error_=false;result_row_=desired;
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
    const sr::Hit* selected_hit()const{if(search_.ranking()||result_row_>=result_used())return nullptr;return file_results_?&search_.pages().file(result_row_).first:&search_.pages().record(result_row_);}
    void open_result(){
        const auto* ptr=selected_hit();if(!ptr)return;const sr::Hit hit=*ptr;search_error_=false;
        if(!source_.open(hit.name)||!open_view(hit.ordinal)||(hit.ordinal&&(view_.selected().ordinal!=hit.ordinal||view_.selected().physical!=hit.physical||std::memcmp(view_.selected().frame.bytes,hit.frame,48)))){
            (void)source_.close();search_error_=true;set_dirty();return;
        }
        std::strcpy(active_name_,hit.name);hit_return_nav_=navigation_;hit_view_=true;absolute_=true;change_first_=0;change_count_=0;error_=Error::none;navigation_.reset();enter(hit.ordinal?Mode::records:Mode::info);
    }
    void back_from_hit(){hit_view_=false;navigation_=hit_return_nav_;field_=0;touch_armed_=false;if(!source_.close())search_error_=true;set_dirty();}
    const char* scope_label()const{return query_.scope==sr::Scope::all?"ALL FILES":query_.scope==sr::Scope::file?"THIS FILE":"PERIOD";}
    const char* rank_label()const{return rank_mode_==0?"STANDARD":rank_mode_==1?"TOP 10 STRONGEST":rank_mode_==2?"TOP 10 FRAMES":rank_mode_==3?"TOP 10 MOST SESSIONS":"TOP 10 OBSERVATIONS";}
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
        heading("ARCHIVE SEARCH");const auto ink=uc::row(field_==0);rect(0,16,240,16,ink.bg);text(0,16,"Scope:",pal::primary,ink.bg);text(96,16,scope_label(),pal::time,ink.bg);
        rect(0,32,240,16,pal::panel);text(80,32,"MIN",pal::accent,pal::panel);text(168,32,"MAX",pal::accent,pal::panel);text(216,32,"NOT",pal::accent,pal::panel);
        for(unsigned i=0;i<5;++i){const int y=48+int(i)*16;const char* key=i==0?"MHz":i==1?"dBFS":i==2?"BW kHz":i==3?"Delta":"Time(s)";text(0,y,key,pal::primary);const unsigned f=1+3*i;filter_cell(1+2*i,f,64,y,80);filter_cell(2+2*i,f+1,144,y,72);
            const bool inv=query_.inverted&(1u<<i);const uint16_t bg=field_==f+2?pal::selection:pal::background;text(216,y,inv?"[X]":"[ ]",inv?pal::warning:pal::muted,bg);}
        group(128,"DATE / TIME");date_cell(false);date_cell(true);
        text(0,176,"File name:",pal::primary);filter_cell(13,18,96,176,144);
        group(192,"RESULT MODE");const uint16_t bg=field_==19?pal::selection:pal::background;text(0,208,rank_label(),pal::time,bg);
        if(input_error_)text(0,224,input_error_,pal::danger);
        else if(query_.scope==sr::Scope::period&&!query_.rtc.enabled)text(0,224,"PERIOD NEEDS DATE",pal::warning);
        else if(field_>=16&&field_<=17)text(0,224,"YYYYMMDD[hhmmss]",pal::muted);
        else if(field_>0&&field_<16&&catalog::filter_col(field_-1)<2){const unsigned f=catalog::filter_bound(field_-1);text(0,224,*filter_value(f)?filter_value(f):"EMPTY = OFF",pal::muted);}
        else text(0,224,query_.ignore==fac::Filter::all?"IGNORE: ALL":query_.ignore==fac::Filter::only?"IGNORE: ONLY":"IGNORE: EXCLUDE",pal::time);
        buttons("BACK","RESET","START","IGNORE");
    }
    void wide_number(int x,int y,uint64_t v,uint16_t color=pal::primary,uint16_t bg=pal::background){char b[21];unsigned i=20;b[i]=0;do{b[--i]=char('0'+v%10u);v/=10u;}while(v);text(x,y,b+i,color,bg);}
    __attribute__((noinline)) void progress_field(int y,const char* key,uint64_t v,uint16_t c=pal::primary){text(0,y,key,pal::muted);wide_number(120,y,v,c);}
    void paint_search_run(){heading("SEARCHING / READ ONLY");full_name(24,search_.current_name());progress_field(64,"FILES VISITED",search_.visited());progress_field(80,"VALID FILES",search_.valid());progress_field(96,"BAD FILES",search_.bad(),pal::warning);progress_field(112,"NAME SKIPPED",search_.skipped());progress_field(128,"FRAMES READ",search_.scanned());if(search_.ranking()){progress_field(144,"RANK PASS",search_.ranks().pass());progress_field(160,"FREQ COUNTED",search_.ranks().distinct());}else{progress_field(144,"MATCHED FILES",search_.pages().files());progress_field(160,"MATCHED REC",search_.pages().records());}
        const auto n=search_.frames();if(n){const unsigned w=unsigned(uint64_t(search_.index())*240/n);rect(0,184,240,5,pal::panel);if(w)rect(0,184,int(w),5,pal::accent);}text(0,208,"ONLY COMPLETED FILES COUNT",pal::muted);text(0,224,search_.ranking()?"STOP DISCARDS RANKING":"STOP RETAINS VERIFIED RESULTS",pal::muted);
        draw_button(button_spec(1,248,238,true),"STOP");}
    void paint_rank(){
        heading(rank_label());text(0,16,"No",pal::accent);text(32,16,"MHz",pal::accent);text(112,16,rank_mode_==1?"dBFS":rank_mode_==2?"Frames":rank_mode_==3?"Files":"Records",pal::accent);
        const unsigned n=result_used();
        for(unsigned i=0;i<n;++i){const int y=32+i*16;const auto& r=search_.ranks().row(rank_mode_-1,i);if(!(dirty_bands_&(1u<<(i+2))))continue;const auto ink=uc::row(i==result_row_);rect(0,y,240,16,ink.bg);number(0,y,i+1,2,ink.fg,ink.bg);char f[9];hlog_freq(f,r.khz);text(24,y,f,pal::accent,ink.bg);
            if(rank_mode_==1){char db[7];hlog_db(db,r.peak);text(112,y,db,ink.fg,ink.bg);}
            else{const uint64_t v=rank_mode_==2?r.hits:rank_mode_==3?r.sessions:r.observations;if(v<=9999999999999999ULL)wide_number(112,y,v,ink.fg,ink.bg);else text(112,y,"SEE BELOW",ink.fg,ink.bg);}}
        if(n){const auto& r=search_.ranks().row(rank_mode_-1,result_row_);text(0,192,rank_mode_==4?"Records":"Frames",pal::primary);wide_number(80,192,rank_mode_==4?r.observations:r.hits,pal::success);field_number(0,208,"Files",80,r.sessions,10);}
        text(0,224,search_.state()!=ArchiveSearch::State::done?"RANK INCOMPLETE / STOP":search_.quality().affected?"PARTIAL / RF LOSS":search_.bad()?"DONE / SOME FILES INVALID":search_.quality().stopped?"DONE / STOP":"DONE / CRC OK",search_.state()!=ArchiveSearch::State::done||search_.quality().affected||search_.bad()||search_.quality().stopped?pal::warning:pal::success);
        buttons("BACK","MODE","FIND","");
    }
    void paint_results(){
        if(search_.ranking()){paint_rank();return;}
        heading(file_results_?"FOUND FILES":"FOUND RECORDS");if(result_total()<=999999u)count(result_used()?uint32_t(result_first()+result_row_+1):0,uint32_t(result_total()));
        if(file_results_){text(0,16,"FILE NAME",pal::muted);text(176,16,"MATCHES",pal::muted);}else record_head("~TIME",true);
        for(unsigned i=0;i<result_used();++i){if(!(dirty_bands_&(1u<<(i+2))))continue;const int y=32+int(i)*16;const auto ink=uc::row(i==result_row_);
            if(file_results_){const auto& f=search_.pages().file(i);char leaf[21];std::memset(leaf,' ',20);leaf[20]=0;const char* stem=f.first.name+7;const size_t n=std::strlen(stem)-4;std::memcpy(leaf,stem,n>19?19:n);if(n>19)leaf[19]='~';text(0,y,leaf,ink.fg,ink.bg);number(160,y,f.matches,10,ink.fg,ink.bg);}
            else{const auto& h=search_.pages().record(i);hm::ArchiveFrame f{};std::memcpy(f.bytes,h.frame,48);char t[10];if(h.rtc)record_clock(t,h.rtc);else std::strcpy(t,"--:--:--");render_record(unsigned(y)|(unsigned(i==result_row_)<<9),f,t);}}
        if(const auto* h=selected_hit())full_name(176,h->name);else text(0,176,"NO MATCHES ON PAGE",pal::warning);
        text(0,208,"MATCHES",pal::muted);wide_number(64,208,result_total());text(0,224,search_error_?"RESULT STALE / READ ERROR":search_.state()==ArchiveSearch::State::stopped?"PARTIAL / STOPPED":search_.state()==ArchiveSearch::State::error?"PARTIAL / IO ERROR":search_.quality().affected?"PARTIAL / RF LOSS":search_.bad()?"DONE / SOME FILES INVALID":search_.quality().stopped?"DONE / STOP":"DONE / ENCODER: PAGE",search_error_?pal::danger:search_.quality().affected?pal::warning:pal::muted);
        buttons("BACK",file_results_?"RECS":"FILES","OPEN","");
    }
    Painter* paint_target_=nullptr;Coord paint_x_=0,paint_y_=0;
    NavigationView& nav_;HlogSource source_;HlogViewport<HlogSource> view_;ArchiveCatalog archive_;catalog::Navigation navigation_;
    catalog::Sort sort_=catalog::Sort::newest;uint8_t file_row_=0,field_=0,touch_field_=0;Mode touch_mode_=Mode::files;Error error_=Error::none;bool absolute_=true,touch_armed_=false;
    char action_name_[HlogSource::name_capacity]{};catalog::CatalogKey delete_key_{};HlogPreview delete_preview_{};std::string edit_text_;hm::ArchiveFrame changes_[8]{};uint32_t change_first_=0;unsigned change_count_=0;
    ArchiveSearch search_;sr::Query query_;catalog::Navigation saved_nav_,hit_return_nav_;
    char active_name_[48]{},search_single_[48]{},bound_text_[12][16]{};const char* input_error_=nullptr;
    uint8_t edit_row_=0,result_row_=0,rank_mode_=0;uint32_t saved_ordinal_=0;bool saved_record_=false,saved_absolute_=true,hit_view_=false,file_results_=true,search_error_=false;
    an::Cache analysis_;hm::ArchiveReader analysis_reader_;uint32_t analysis_index_=0,origin_key_=0;uint8_t analysis_state_=0,analysis_mode_=0;
    uint32_t dirty_bands_=all_bands,generation_=0,paint_generation_=0,paint_first_=0,paint_count_=0,paint_sel_=0;unsigned paint_variant_=0,paint_field_=0;Mode paint_mode_=Mode::count;Error paint_error_=Error::none;uint8_t paint_analysis_mode_=0,paint_analysis_state_=0;bool force_=true,paint_search_error_=false;
    // The frame callback is destroyed before all state it references.
    MessageHandlerRegistration search_handler_{Message::ID::DisplayFrameSync,[this](Message*){search_tick();}};
};
class HlogView final:public View {
public:explicit HlogView(NavigationView& nav):page_(nav){add_children({&page_});page_.begin();}
    static void operator delete(void* p) noexcept{if(p)chHeapFree(p);}
    std::string title()const override{return "n-HLOG FAC-01";}void focus()override{page_.focus();}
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
extern "C" {
__attribute__((section(".external_app.app_neptun_ui_lab.application_information"),used))
application_information_t _application_information_neptun_ui_lab={
(uint8_t*)0,ui::external_app::neptun_ui_lab::initialize_app,CURRENT_HEADER_VERSION,VERSION_MD5,"n-HLOG",
{0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},ui::Color::cyan().v,app_location_t::UTILITIES,-1,{0,0,0,0},0};
}
