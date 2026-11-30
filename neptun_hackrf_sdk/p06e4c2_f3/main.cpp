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
// FSM_BEGIN
enum class LabState { Cold, Armed, Cancelled, Blocked, Wait, Live, Error, Stopped };
enum class LabEvent { Start, Stop, SampleValid, SampleInvalid, Timeout, ModeChanged };
enum class LabAction { None, Launch, Shutdown };
struct LabTransition { LabState state; LabAction action; };
constexpr LabTransition transition(LabState s,LabEvent e,bool busy=false){
    using S=LabState; using E=LabEvent; using A=LabAction;
    if(e==E::Start){
        if(s==S::Cold||s==S::Cancelled||s==S::Armed){
            if(busy)return {S::Blocked,A::None};
            if(s==S::Armed)return {S::Wait,A::Launch};
            return {S::Armed,A::None};
        }
    }else if(e==E::Stop){
        if(s==S::Armed)return {S::Cancelled,A::None};
        if(s==S::Wait||s==S::Live||s==S::Error)return {S::Stopped,A::Shutdown};
    }else if(s==S::Wait||s==S::Live){
        if(e==E::ModeChanged||e==E::Timeout||(s==S::Live&&e==E::SampleInvalid))
            return {S::Error,A::None};
        if(e==E::SampleValid)return {S::Live,A::None};
    }
    return {s,A::None};
}
// Fixed-width characters, not a compiler-generated pointer table.
struct LabText { char status[32]; char note[32]; };
static constexpr LabText fsm_text[]
    __attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fsm_text"))) = {
    {"F3 COLD BOOT ONLY","START TO ARM"},
    {"F3 ARMED","START CONFIRM / STOP CANCEL"},
    {"F3 ARM CANCELLED","START TO ARM AGAIN"},
    {"F3 POWER CYCLE FIRST","EXIT THEN POWER OFF/ON"},
    {"F3 WAIT SAMPLE","WAIT UP TO 5 SEC"},
    {"F3 SAMPLE OK","STOP OR EXIT"},
    {"F3 TELEMETRY ERROR","POWER OFF - END TEST"},
    {"F3 STOPPED","EXIT THEN POWER OFF/ON"},
    {"F3 STATE ERROR","POWER OFF"}
};
static_assert(sizeof(fsm_text)==576,"FSM text layout");
static_assert(static_cast<unsigned>(LabState::Cold)==0 &&
              static_cast<unsigned>(LabState::Armed)==1 &&
              static_cast<unsigned>(LabState::Cancelled)==2 &&
              static_cast<unsigned>(LabState::Blocked)==3 &&
              static_cast<unsigned>(LabState::Wait)==4 &&
              static_cast<unsigned>(LabState::Live)==5 &&
              static_cast<unsigned>(LabState::Error)==6 &&
              static_cast<unsigned>(LabState::Stopped)==7,"FSM state order");
constexpr unsigned state_index(LabState s){
    const unsigned i=static_cast<unsigned>(s);
    return i<8u?i:8u;
}
constexpr const char* state_text(LabState s){return fsm_text[state_index(s)].status;}
constexpr const char* state_note(LabState s){return fsm_text[state_index(s)].note;}
// FSM_END
class M4LabView final : public View {
public:
    explicit M4LabView(NavigationView& nav);
    M4LabView(const M4LabView&)=delete;
    M4LabView& operator=(const M4LabView&)=delete;
    ~M4LabView() override {shutdown_owned();}
    std::string title() const override {return "NEPTUN M4 C2F3";}
    void focus() override {start_button.focus();}
private:
    LabState state_{LabState::Cold};
    bool owned_{false};
    uint32_t started_at_{0},last_{0};
    void start();
    void stop();
    void sample();
    void render(Text& t,uint32_t n);
    void show_state();
    void clear_m4();
    void shutdown_owned();
    void apply(LabTransition t);
    Text l0{{4,8,152,16},"M4 CORE BYTES"};
    Text v0{{168,8,68,16},"------"};
    Text l1{{4,32,152,16},"M4 STACK FREE"};
    Text v1{{168,32,68,16},"------"};
    Text l2{{4,56,152,16},"M4 CPU PCT"};
    Text v2{{168,56,68,16},"------"};
    Text l3{{4,80,152,16},"M4 READY"};
    Text v3{{168,80,68,16},"------"};
    Text l4{{4,104,152,16},"M0 CORE BYTES"};
    Text v4{{168,104,68,16},"------"};
    Text l5{{4,128,152,16},"M0 HEAP BYTES"};
    Text v5{{168,128,68,16},"------"};
    Text status{{4,164,232,16},"F3 COLD BOOT ONLY"};
    Text note{{4,188,232,16},"START TO ARM"};
    Button start_button{{4,220,112,26},"START"};
    Button stop_button{{124,220,112,26},"STOP"};
    Button exit_button{{4,252,232,26},"EXIT"};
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
void M4LabView::show_state(){
    status.set(state_text(state_));
    note.set(state_note(state_));
}
void M4LabView::clear_m4(){
    v0.set("------");v1.set("------");v2.set("------");v3.set("------");
}
void M4LabView::shutdown_owned(){
    if(!owned_)return;
    shared_memory.request_m4_performance_counter=0;
    baseband::shutdown();
    owned_=false;
}
void M4LabView::apply(LabTransition t){
    if(t.action==LabAction::Launch){
        // Cold-boot confirmation is an operator precondition, not proof of halt.
        // Stock panic guards remain; do not reset or stop unowned M4.
        baseband::run_image(portapack::spi_flash::image_tag_t{'N','M','E','2'});
        owned_=true;
        shared_memory.m4_heap_usage=UINT32_MAX;
        shared_memory.m4_stack_usage=UINT16_MAX;
        shared_memory.m4_performance_counter=UINT8_MAX;
        started_at_=chTimeNow();
        shared_memory.request_m4_performance_counter=1;
    }else if(t.action==LabAction::Shutdown){
        shutdown_owned();
    }
    if(t.state!=state_){
        state_=t.state;
        if(state_!=LabState::Live)clear_m4();
        show_state();
    }
}
void M4LabView::start(){
    const bool busy=shared_memory.baseband_ready || shared_memory.baseband_message!=nullptr ||
       shared_memory.request_m4_performance_counter!=0 || shared_memory.m4_panic_msg[0]!=0;
    apply(transition(state_,LabEvent::Start,busy));
}
void M4LabView::stop(){
    apply(transition(state_,LabEvent::Stop));
}
void M4LabView::sample(){
    const uint32_t now=chTimeNow();
    if(now-last_<MS2ST(250))return;
    last_=now;
    size_t heap=0;chHeapStatus(nullptr,&heap);
    render(v4,chCoreStatus());render(v5,heap);
    if(!owned_||(state_!=LabState::Wait&&state_!=LabState::Live))return;
    if(shared_memory.request_m4_performance_counter!=1){
        apply(transition(state_,LabEvent::ModeChanged));return;
    }
    const auto core=shared_memory.m4_heap_usage;
    const auto words=shared_memory.m4_stack_usage;
    const auto cpu=shared_memory.m4_performance_counter;
    const bool ready=shared_memory.baseband_ready;
    if(ready&&core>0&&core<=125320u&&words<=1024u&&cpu<=100u){
        apply(transition(state_,LabEvent::SampleValid));
        render(v0,core);render(v1,static_cast<uint32_t>(words)*4u);render(v2,cpu);render(v3,1);
    }else if(state_==LabState::Wait&&now-started_at_>=MS2ST(5000)){
        apply(transition(state_,LabEvent::Timeout));
    }else{
        apply(transition(state_,LabEvent::SampleInvalid));
    }
}
void initialize_app(NavigationView& nav){nav.push<M4LabView>();}
}
extern "C" {
__attribute__((section(".external_app.app_neptun_ui_lab.application_information"),used))
application_information_t _application_information_neptun_ui_lab={
    (uint8_t*)0,ui::external_app::neptun_ui_lab::initialize_app,
    CURRENT_HEADER_VERSION,VERSION_MD5,"NEPTUN M4 C2F3",
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v,app_location_t::UTILITIES,-1,{'N','M','E','2'},0
};
}
