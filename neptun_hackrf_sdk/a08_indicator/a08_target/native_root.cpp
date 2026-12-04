// SPDX-License-Identifier: GPL-2.0-or-later
// Internal RC1 root integration candidate. No live backend is attached yet.
// This TU must not be distributed as a complete RC1.
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_navigation.hpp"
#include "external_app.hpp"
#include "local_button.cpp"
#include "native_view.cpp"
#include "native_profile.cpp"
namespace ui::external_app::neptun_indicator {
// One ownership transfer, using the pinned native push_view API.
static __attribute__((noipa)) void show_owned(NavigationView& nav,View* v){
    nav.push_view(std::unique_ptr<View>(v));
}
class ControllerView final:public NativeView {
public:
    explicit ControllerView(NavigationView& nav)
        :NativeView(Actions{this,request}),nav_(nav){
        active_.name.assign("LAB / NOT READY");
        active_.generation=1;active_.revision=1;
        active_.entries=entries_;active_.capacity=capacity;
        refresh();
    }
    void focus() override {
        // Returning from editor by system Back cancels uncommitted draft.
        editor_.cancel();
        refresh();NativeView::focus();
    }
private:
    // Internal integration storage bound only. Product capacity and heap
    // acceptance must be established separately.
    static constexpr size_t capacity=8;
    static constexpr int64_t lo=0,hi=7000000000LL;
    NavigationView& nav_;
    pe::Entry entries_[capacity]{},draft_[capacity]{};
    pe::Profile active_{};
    pe::Editor editor_{};
    size_t page_{};
    static void request(void* p,Command c,unsigned slot){
        static_cast<ControllerView*>(p)->dispatch_request(c,slot);
    }
    static bool stopped(void*){return true;}
    static void finished(void* p,bool){
        auto& self=*static_cast<ControllerView*>(p);
        self.nav_.pop();
    }
    void refresh(){
        if(page_>=active_.count)page_=0;
        set_profile(active_.name.text(),false);
        for(unsigned i=0;i<geom::visible_rows;++i){
            const size_t j=page_+i;
            if(j>=active_.count){clear(i);continue;}
            const auto& e=entries_[j];
            const auto a=pe::format_hz(e.settings.range.start);
            const auto b=pe::format_hz(e.settings.range.stop);
            char range[42]{};size_t n=0;
            for(const char* x=a.data;*x&&n<19;++x)range[n++]=*x;
            range[n++]='-';
            for(const char* x=b.data;*x&&n<39;++x)range[n++]=*x;
            present(i,e.name.text(),std::string_view(range,n),e.enabled,e.settings.audio,model::ViewRecord{});
        }
    }
    void edit(size_t index){
        if(editor_.begin(active_,draft_,capacity,lo,hi)!=pe::Result::Ok)return;
        show_owned(nav_,new NativeProfile(nav_,editor_,active_,ProfileActions{this,stopped,finished},index));
    }
    void dispatch_request(Command c,unsigned slot){
        const size_t j=page_+slot;
        if(c==Command::Run){set_profile("RX NOT READY",false);return;}
        if(c==Command::Volume){set_profile("AUDIO NOT READY",false);return;}
        if(c==Command::Page){
            page_+=geom::visible_rows;if(page_>=active_.count)page_=0;refresh();return;
        }
        if(c==Command::Profiles){edit(0);return;}
        if(c==Command::Settings){edit(page_);return;}
        if(j>=active_.count)return;
        if(c==Command::Select){edit(j);return;}
        if(active_.revision==UINT64_MAX)return;
        if(c==Command::Enable)entries_[j].enabled=!entries_[j].enabled;
        else if(c==Command::Audio)entries_[j].settings.audio=!entries_[j].settings.audio;
        else return;
        ++active_.revision;refresh();
    }
};
void initialize_app(NavigationView& nav){show_owned(nav,new ControllerView(nav));}
}
extern "C" {
__attribute__((section(".external_app.app_neptun_indicator.application_information"),used))
application_information_t _application_information_neptun_indicator={
    (uint8_t*)0,ui::external_app::neptun_indicator::initialize_app,
    CURRENT_HEADER_VERSION,VERSION_MD5,"n-INDICATOR",
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v,app_location_t::UTILITIES,-1,{0,0,0,0},0
};
}
