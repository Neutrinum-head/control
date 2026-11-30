// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_navigation.hpp"
#include "external_app.hpp"
#include "event_m0.hpp"
#include "baseband_api.hpp"
#include "portapack_shared_memory.hpp"
#include "ch.h"
namespace ui::external_app::neptun_ui_lab {
class M4LabView final : public View {
public:
    explicit M4LabView(NavigationView& nav);
    M4LabView(const M4LabView&)=delete;
    M4LabView& operator=(const M4LabView&)=delete;
    ~M4LabView() override {stop();}
    std::string title() const override {return "NEPTUN M4 C2F1";}
    void focus() override {start_button.focus();}
private:
    bool owned_{false},started_{false},fresh_{false},armed_{false};
    uint32_t started_at_{0},last_{0};
    void start();
    void stop();
    void sample();
    void render(Text& t,uint32_t n);
    Text l0{{4,8,152,16},"M4 CORE BYTES"};
    Text v0{{168,8,68,16},"------"};
    Text l1{{4,32,152,16},"M4 STACK BYTES"};
    Text v1{{168,32,68,16},"------"};
    Text l2{{4,56,152,16},"M4 CPU PCT"};
    Text v2{{168,56,68,16},"------"};
    Text l3{{4,80,152,16},"M4 READY"};
    Text v3{{168,80,68,16},"------"};
    Text l4{{4,104,152,16},"M0 CORE BYTES"};
    Text v4{{168,104,68,16},"------"};
    Text l5{{4,128,152,16},"M0 HEAP BYTES"};
    Text v5{{168,128,68,16},"------"};
    Text status{{4,164,232,16},"F1 COLD BOOT ONLY"};
    Text note{{4,188,232,16},"F1 STOCK TELEMETRY"};
    Button start_button{{4,244,112,26},"ARM / START"};
    Button stop_button{{124,244,112,26},"M4 STOP"};
    Button exit_button{{4,272,232,26},"F1 EXIT"};
    MessageHandlerRegistration frame_handler{Message::ID::DisplayFrameSync,[this](const Message* const){sample();}};
};
M4LabView::M4LabView(NavigationView& nav){
    add_children({&l0,&v0,&l1,&v1,&l2,&v2,&l3,&v3,&l4,&v4,&l5,&v5,&status,&note,&start_button,&stop_button,&exit_button});
    start_button.on_select=[this](Button&){start();};
    stop_button.on_select=[this](Button&){stop();};
    exit_button.on_select=[&nav](Button&){nav.pop();};
}
void M4LabView::render(Text& t,uint32_t n){
    if(n>999999)n=999999;
    char d[6];for(int i=5;i>=0;--i){d[i]=static_cast<char>('0'+n%10);n/=10;}
    t.set(std::string_view{d,sizeof(d)});
}
void M4LabView::start(){
    if(owned_||started_){status.set("F1 POWER CYCLE FIRST");return;}
    // Conservative cold-boot precondition; ready=false is NOT proof of halt.
    // Do not clear another processor's mailbox, ready flag, or telemetry.
    if(shared_memory.baseband_ready || shared_memory.baseband_message!=nullptr ||
       shared_memory.request_m4_performance_counter!=0 || shared_memory.m4_panic_msg[0]!=0){
        armed_=false;
        status.set("F1 POWER CYCLE FIRST");return;
    }
    if(!armed_){
        armed_=true;
        status.set("F1 CONFIRM COLD BOOT");return;
    }
    armed_=false;
    // Stock run_image retains its own busy and ready-timeout panic guards.
    baseband::run_image(portapack::spi_flash::image_tag_t{'N','M','E','2'});
    owned_=true;started_=true;fresh_=false;
    shared_memory.m4_heap_usage=UINT32_MAX;
    shared_memory.m4_stack_usage=UINT16_MAX;
    shared_memory.m4_performance_counter=UINT8_MAX;
    started_at_=chTimeNow();
    shared_memory.request_m4_performance_counter=1;
    status.set("F1 WAIT SAMPLE");
}
void M4LabView::stop(){
    armed_=false;
    if(!owned_)return;
    shared_memory.request_m4_performance_counter=0;
    baseband::shutdown();
    owned_=false;fresh_=false;
    v0.set("------");v1.set("------");v2.set("------");v3.set("------");
    status.set("F1 STOPPED");
}
void M4LabView::sample(){
    const uint32_t now=chTimeNow();
    if(now-last_<250u)return;
    last_=now;
    size_t heap=0;chHeapStatus(nullptr,&heap);
    render(v4,chCoreStatus());render(v5,heap);
    if(!owned_)return;
    if(shared_memory.request_m4_performance_counter!=1){status.set("F1 MODE CHANGED");return;}
    const auto core=shared_memory.m4_heap_usage;
    const auto words=shared_memory.m4_stack_usage;
    const auto cpu=shared_memory.m4_performance_counter;
    const bool ready=shared_memory.baseband_ready;
    render(v3,ready?1:0);
    if(ready&&core<=131072u&&words<=1024u&&cpu<=100u){
        fresh_=true;render(v0,core);render(v1,static_cast<uint32_t>(words)*4u);render(v2,cpu);
        status.set("F1 SAMPLE OK");
    }else if(!fresh_&&now-started_at_>=5000u){status.set("F1 NO SAMPLE");}
}
void initialize_app(NavigationView& nav){nav.push<M4LabView>();}
}
extern "C" {
__attribute__((section(".external_app.app_neptun_ui_lab.application_information"),used))
application_information_t _application_information_neptun_ui_lab={
    (uint8_t*)0,ui::external_app::neptun_ui_lab::initialize_app,
    CURRENT_HEADER_VERSION,VERSION_MD5,"NEPTUN M4 C2F1",
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v,app_location_t::UTILITIES,-1,{'N','M','E','2'},0
};
}
