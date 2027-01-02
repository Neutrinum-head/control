// SPDX-License-Identifier: GPL-2.0-or-later
// n-HLOG: independent M0-only NHJ v3 viewer, source candidate for n_261211.
// Uses neutral app slot in an isolated build; do not register with HUNTER simultaneously.
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_painter.hpp"
#include "ui_navigation.hpp"
#include "external_app.hpp"
#include "hlog_fat_source.hpp"
#include "ch.h"
#include "hlog_reader.hpp"
#include <cstring>
#include <new>
#include <utility>
namespace ui::external_app::neptun_ui_lab {
namespace hm=hunter_pro::p03;
static constexpr size_t heap_reserve=2048;
static size_t free_heap(){size_t pool=0;chHeapStatus(nullptr,&pool);return pool+chCoreStatus();}
__attribute__((noinline,noipa)) static View* push_owned(NavigationView& nav,View* view){return nav.push_view(std::unique_ptr<View>(view));}
template<class F> static void bind_button(Button& button,F&& fn){using Action=std::function<void(Button&)>;button.on_select.~Action();new(static_cast<void*>(&button.on_select)) Action(std::forward<F>(fn));}
static void digits(char* p,unsigned n,uint32_t v){while(n){p[--n]=char('0'+v%10);v/=10;}}
static void signed_db(char* p,int32_t v){*p++=v<0?'-':'+';const uint32_t a=v<0?uint32_t(-int64_t(v)):uint32_t(v);digits(p,3,a/10);p[3]='.';p[4]=char('0'+a%10);}
class Page final:public Widget{
public:
    Page():Widget({4,4,232,236}){set_focusable(true);}
    void show(const hm::HlogInfo& info,const hm::HlogPage& data,uint32_t first){info_=info;data_=data;first_=first;ready_=true;choosing_=false;set_dirty();}
    void reset(){ready_=false;choosing_=false;set_dirty();}
    void choose(const char* name,uint32_t index){for(unsigned i=0;i<29;++i){filename_[i]=name[i];if(!name[i])break;}filename_[29]=0;first_=index;ready_=false;choosing_=true;set_dirty();}
    void paint(Painter& p)override{const auto r=screen_rect();const auto bg=Color::black();const auto& font=style().font;p.fill_rectangle(r,bg);
        auto line=[&](int y,const char* s,Color c){p.draw_string(Point{r.left(),r.top()+y},font,c,bg,s);};
        if(choosing_){line(0,"SELECT NHJ",Color::cyan());char index[]="FILE 00000000";digits(index+5,8,first_+1);line(32,index,Color::white());line(64,filename_,Color::green());line(112,"PREV / NEXT: choose file",Color::white());line(144,"LOAD: open selected file",Color::white());return;}
        if(!ready_){line(0,"OPEN NHJ v3",Color::cyan());return;}
        char summary[]="OBS 000000 LOSS 000000";digits(summary+4,6,info_.observations);const uint64_t losses=uint64_t(info_.fifo)+info_.store+info_.detector;digits(summary+16,6,losses>999999?999999:uint32_t(losses));line(0,summary,losses||info_.stop?Color::yellow():Color::green());
        char stat[]="STOP 000000 / 000000 ms";digits(stat+5,6,info_.stop);digits(stat+14,6,info_.duration>999999?999999:info_.duration);line(16,stat,Color::white());
        char index[]="FRAME 00000000 / 00000000";digits(index+6,8,first_+1);digits(index+17,8,info_.frames);line(32,index,Color::cyan());
        line(48," t(s)    MHz     dBFS  BWk",Color::cyan());
        for(unsigned i=0;i<data_.count;++i){const auto& f=data_.rows[i];char row[29];std::memset(row,' ',28);row[28]=0;const auto kind=hm::ArchiveEntry::get(f.bytes)&255u;
            if(kind==hm::ArchiveFrame::observation){digits(row,6,f.word(1)/1000);digits(row+7,4,f.word(0)/1000);row[11]='.';digits(row+12,3,f.word(0)%1000);signed_db(row+16,hm::ArchiveEntry::signed32(f.word(5)));digits(row+23,5,f.word(2));}
            else{const char* label=kind==1?"HEADER":kind==3?"FOOTER":kind==4?"CONTEXT":kind==5?"USER RANGES":kind==6?"IGNORE":kind==7?"RTC ORIGIN":"LIVE SETTINGS";std::memcpy(row,label,std::strlen(label));}
            line(64+int(i)*18,row,kind==hm::ArchiveFrame::observation?Color::white():Color::cyan());}
    }
private:hm::HlogInfo info_{};hm::HlogPage data_{};uint32_t first_=0;char filename_[30]{};bool ready_=false,choosing_=false;
};
class HlogView final:public View{
public:
    explicit HlogView(NavigationView& nav):nav_(nav){add_children({&page_,&open_,&prev_,&next_,&exit_});
        bind_button(open_,[this](Button&){if(choosing_){load();return;}if(!source_.close()){nav_.display_modal("HLOG","CLOSE ERROR");return;}reader_={};page_.reset();if(select(0)){choosing_=true;open_.set_text("LOAD");}});
        bind_button(prev_,[this](Button&){if(choosing_){if(file_index_)select(file_index_-1);return;}if(first_>=hm::HlogPage::capacity){first_-=hm::HlogPage::capacity;refresh();}});
        bind_button(next_,[this](Button&){if(choosing_){if(file_index_!=UINT32_MAX)select(file_index_+1);return;}if(reader_.valid()&&first_<reader_.info().frames&&reader_.info().frames-first_>hm::HlogPage::capacity){first_+=hm::HlogPage::capacity;refresh();}});
        bind_button(exit_,[this](Button&){nav_.pop();});}
    static void operator delete(void* p) noexcept{if(p)chHeapFree(p);}
    std::string title()const override{return "n-HLOG";}void focus()override{open_.focus();}
private:
    bool select(uint32_t index){const auto result=source_.find(index,filename_);if(result==HlogSource::Find::ok){file_index_=index;page_.choose(filename_,index);return true;}if(result==HlogSource::Find::error||index==0)nav_.display_modal("HLOG",result==HlogSource::Find::error?"DIRECTORY ERROR":"NO NHJ FILES");return false;}
    void load(){first_=0;if(!source_.open(filename_)||!reader_.open(source_)){(void)source_.close();nav_.display_modal("HLOG","INVALID / INCOMPLETE NHJ");return;}choosing_=false;open_.set_text("FILES");refresh();}
    void refresh(){hm::HlogPage data{};if(!reader_.page(source_,first_,data)){page_.reset();nav_.display_modal("HLOG","READ / CRC ERROR");return;}page_.show(reader_.info(),data,first_);}
    NavigationView& nav_;HlogSource source_{};hm::HlogReader<HlogSource> reader_{};uint32_t first_=0,file_index_=0;char filename_[HlogSource::name_capacity]{};bool choosing_=false;Page page_{};
    Button open_{{2,248,58,32},"OPEN"},prev_{{62,248,58,32},"PREV"},next_{{122,248,58,32},"NEXT"},exit_{{182,248,56,32},"EXIT"};
};
static_assert(sizeof(HlogView)<=14u*1024u,"HLOG heap limit");
__attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.hlog_budget"))) static const volatile uint32_t hlog_budget[2]={sizeof(HlogView),heap_reserve};
void initialize_app(NavigationView& nav){
    if(free_heap()<hlog_budget[0]+hlog_budget[1]+16){nav.display_modal("HLOG","RAM LOW");return;}
    auto* raw=chHeapAlloc(nullptr,hlog_budget[0]);if(!raw){nav.display_modal("HLOG","RAM ALLOC FAIL");return;}
    if(free_heap()<heap_reserve){chHeapFree(raw);return;}
    auto* view=::new(raw) HlogView(nav);
    if(free_heap()<heap_reserve){delete view;return;}
    (void)push_owned(nav,view);
}
}
extern "C" {
__attribute__((section(".external_app.app_neptun_ui_lab.application_information"),used))
application_information_t _application_information_neptun_ui_lab={
(uint8_t*)0,ui::external_app::neptun_ui_lab::initialize_app,CURRENT_HEADER_VERSION,VERSION_MD5,"n-HLOG",
{0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},ui::Color::cyan().v,app_location_t::UTILITIES,-1,{0,0,0,0},0};
}
