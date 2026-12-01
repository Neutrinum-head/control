// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_navigation.hpp"
#include "external_app.hpp"
#include "event_m0.hpp"
#include "baseband_api.hpp"
#include "portapack_shared_memory.hpp"
#include "ch.h"
#include <stdint.h>
#include <stddef.h>
namespace ui::external_app::neptun_ui_lab {
#include "trace_wire.hpp"
// FSM_BEGIN
enum class LabState { Cold, Armed, Cancelled, Blocked, Wait, Live, Error, Stopped };
enum class LabEvent { Start, Stop, SampleValid, SampleInvalid, Timeout, ModeChanged };
enum class LabAction { None, Launch, Shutdown };
struct LabTransition { LabState state; LabAction action; };
// Build the two-word result from runtime arguments, not anonymous aggregate constants.
// GCC 9.2 noipa isolates this small helper from caller specialization.
__attribute__((noipa)) static LabTransition transition_result(LabState state,LabAction action){
    return {state,action};
}
LabTransition transition(LabState s,LabEvent e,bool busy=false){
    using S=LabState; using E=LabEvent; using A=LabAction;
    if(e==E::Start){
        if(s==S::Cold||s==S::Cancelled||s==S::Armed){
            if(busy)return transition_result(S::Blocked,A::None);
            if(s==S::Armed)return transition_result(S::Wait,A::Launch);
            return transition_result(S::Armed,A::None);
        }
    }else if(e==E::Stop){
        if(s==S::Armed)return transition_result(S::Cancelled,A::None);
        if(s==S::Wait||s==S::Live)return transition_result(S::Stopped,A::Shutdown);
    }else if(s==S::Wait||s==S::Live){
        if(e==E::ModeChanged||e==E::Timeout||(s==S::Live&&e==E::SampleInvalid))
            return transition_result(S::Error,A::None);
        if(e==E::SampleValid)return transition_result(S::Live,A::None);
    }
    return transition_result(s,A::None);
}
// Fixed-width characters, not a compiler-generated pointer table.
struct LabText { char status[32]; char note[32]; };
static constexpr LabText fsm_text[]
    __attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.fsm_text"))) = {
    {"F4 COLD BOOT ONLY","START TO ARM"},
    {"F4 ARMED","START CONFIRM / STOP CANCEL"},
    {"F4 ARM CANCELLED","START TO ARM AGAIN"},
    {"F4 POWER CYCLE FIRST","EXIT THEN POWER OFF/ON"},
    {"F4 WAIT SAMPLE","WAIT UP TO 5 SEC"},
    {"F4 SAMPLE OK","STOP OR EXIT"},
    {"F4 TELEMETRY ERROR","START NEXT / POWER OFF"},
    {"F4 STOPPED","EXIT THEN POWER OFF/ON"},
    {"F4 STATE ERROR","POWER OFF"}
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

struct RawSample { uint32_t core,words,cpu,ready,mode,panic; };
enum class Failure : uint32_t { None=0, Mode=1, Timeout=2, Invalid=3 };
struct Decision { LabEvent event; Failure reason; uint32_t mask; };
constexpr uint32_t invalid_mask(const RawSample& s){
    return (s.mode!=1?1u:0u)|(s.ready!=1?2u:0u)|
           (s.core==0||s.core>125320u?4u:0u)|(s.words>1024u?8u:0u)|(s.cpu>100u?16u:0u);
}
constexpr Decision decide(LabState state,const RawSample& s,bool expired){
    const auto mask=invalid_mask(s);
    if(mask&1u)return {LabEvent::ModeChanged,Failure::Mode,mask};
    if(!mask)return {LabEvent::SampleValid,Failure::None,0};
    if(state==LabState::Wait&&expired)return {LabEvent::Timeout,Failure::Timeout,mask};
    return {LabEvent::SampleInvalid,state==LabState::Live?Failure::Invalid:Failure::None,mask};
}
struct Diagnostic {
    RawSample good{},bad{};
    uint32_t good_count{0},good_tick{0},bad_tick{0},mask{0},phase{0};
    Failure reason{Failure::None};
    void observe(LabState state,const RawSample& s,uint32_t elapsed,Decision d){
        if(reason!=Failure::None)return;
        if(d.reason!=Failure::None){
            bad=s;bad_tick=elapsed;mask=d.mask;phase=static_cast<uint32_t>(state);reason=d.reason;
        }else if(d.event==LabEvent::SampleValid){
            good=s;good_tick=elapsed;++good_count;
        }
    }
};
struct DiagnosticPage { char title[24]; char labels[6][20]; };
static constexpr DiagnosticPage diag_text[]
    __attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.diag_text"))) = {
    {"F4 ERROR RAW HEX",{"RAW CORE","RAW STACK WORDS","RAW CPU","RAW READY","RAW IPC MODE","RAW PANIC BYTE"}},
    {"F4 ERROR META HEX",{"ERROR CODE","INVALID MASK","STATE BEFORE","ELAPSED TICKS","GOOD POLLS","TICKS PER SEC"}},
    {"F4 LAST GOOD HEX",{"GOOD CORE","GOOD STACK WORDS","GOOD CPU","GOOD READY","GOOD IPC MODE","GOOD PANIC BYTE"}},
    {"F4 TIME INFO HEX",{"LAST GOOD TICK","ERROR TICK","GOOD POLLS","TICKS PER SEC","GOOD AGE TICKS","ERROR CODE"}}
};
static_assert(sizeof(diag_text)==576,"diagnostic text layout");
// FSM_END
static constexpr char trace_titles[8][24] __attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.trace_titles")))={
    "R0 STARTUP","R1 FIRST HOOK","R2 REQUEST SEEN","R3 IDLE FIRST",
    "R4 COMPUTE BEGIN","R5 CPU DONE","R6 STACK DONE","R7 PUBLISH"
};
static constexpr char trace_labels[6][8] __attribute__((used,section(".rodata.ui.external_app.neptun_ui_lab.trace_labels")))={"WORD 0","WORD 1","WORD 2","WORD 3","WORD 4","WORD 5"};
class M4LabView final : public View {
public:
    explicit M4LabView(NavigationView& nav);
    M4LabView(const M4LabView&)=delete;
    M4LabView& operator=(const M4LabView&)=delete;
    ~M4LabView() override {shutdown_owned();}
    std::string title() const override {return "NEPTUN F6-F1";}
    void focus() override {start_button.focus();}
private:
    LabState state_{LabState::Cold};
    bool owned_{false};
    Diagnostic diag_{};
    neptun_trace::Record trace_[8]{};
    uint32_t trace_valid_{0};
    bool showing_trace_{false};
    bool trace_empty() const;
    void capture_trace();
    void show_trace(unsigned slot);
    uint32_t page_{0};
    uint32_t started_at_{0},last_{0};
    void start();
    void stop();
    void sample();
    void render(Text& t,uint32_t n);
    void show_state();
    void render_hex(Text& t,uint32_t n);
    void show_diagnostic();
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
    Text status{{4,164,232,16},"F4 COLD BOOT ONLY"};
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
    exit_button.on_select=[this,&nav](Button&){if(state_!=LabState::Error)nav.pop();};
}
void M4LabView::render(Text& t,uint32_t n){
    if(n>999999)n=999999;
    char d[6];for(int i=5;i>=0;--i){d[i]=static_cast<char>('0'+n%10);n/=10;}
    t.set(std::string_view{d,sizeof(d)});
}
void M4LabView::render_hex(Text& t,uint32_t n){
    char d[8];for(int i=7;i>=0;--i){const unsigned v=n&15u;d[i]=static_cast<char>(v<10?'0'+v:'A'+v-10);n>>=4;}
    t.set(std::string_view{d,sizeof(d)});
}
bool M4LabView::trace_empty() const {
    const volatile uint8_t* data=shared_memory.bb_data.data;
    for(unsigned i=0;i<8;++i)if(data[256+i*32]!=0)return false;
    return true;
}
void M4LabView::capture_trace(){
    if(!owned_)return;
    trace_valid_=0;
    for(unsigned i=0;i<8;++i){
        if(neptun_trace::read(shared_memory.bb_data.data,i,trace_[i])&&trace_[i].event==i+1u)
            trace_valid_|=1u<<i;
    }
    if(!(trace_valid_&1u))trace_valid_=0;
}
void M4LabView::show_trace(unsigned slot){
    if(slot>=8)return;
    status.set(trace_titles[slot]);
    note.set(state_==LabState::Error?"START NEXT / POWER OFF":"START NEXT / EXIT");
    l0.set(trace_labels[0]);l1.set(trace_labels[1]);l2.set(trace_labels[2]);
    l3.set(trace_labels[3]);l4.set(trace_labels[4]);l5.set(trace_labels[5]);
    if(!(trace_valid_&(1u<<slot))){clear_m4();v4.set("------");v5.set("------");return;}
    const auto& w=trace_[slot].words;
    render_hex(v0,w[0]);render_hex(v1,w[1]);render_hex(v2,w[2]);
    render_hex(v3,w[3]);render_hex(v4,w[4]);render_hex(v5,w[5]);
}
void M4LabView::show_diagnostic(){
    if(page_>=4){show_trace(page_-4);return;}
    const auto& p=diag_text[page_];
    status.set(p.title);note.set(state_note(LabState::Error));
    l0.set(p.labels[0]);l1.set(p.labels[1]);l2.set(p.labels[2]);
    l3.set(p.labels[3]);l4.set(p.labels[4]);l5.set(p.labels[5]);
    if(page_==1){
        render_hex(v0,static_cast<uint32_t>(diag_.reason));render_hex(v1,diag_.mask);
        render_hex(v2,diag_.phase);render_hex(v3,diag_.bad_tick);
        render_hex(v4,diag_.good_count);render_hex(v5,MS2ST(1000));return;
    }
    if(page_==3){
        if(diag_.good_count){render_hex(v0,diag_.good_tick);render_hex(v4,diag_.bad_tick-diag_.good_tick);}
        else {v0.set("------");v4.set("------");}
        render_hex(v1,diag_.bad_tick);render_hex(v2,diag_.good_count);
        render_hex(v3,MS2ST(1000));render_hex(v5,static_cast<uint32_t>(diag_.reason));return;
    }
    if(page_==2&&!diag_.good_count){
        clear_m4();v4.set("------");v5.set("------");return;
    }
    const RawSample& s=page_==0?diag_.bad:diag_.good;
    render_hex(v0,s.core);render_hex(v1,s.words);render_hex(v2,s.cpu);
    render_hex(v3,s.ready);render_hex(v4,s.mode);render_hex(v5,s.panic);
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
        capture_trace();
        shutdown_owned();
    }
    if(t.state!=state_){
        state_=t.state;
        if(state_!=LabState::Live)clear_m4();
        show_state();
        if(state_==LabState::Error){capture_trace();show_diagnostic();}
    }
}
void M4LabView::start(){
    if(state_==LabState::Error){page_=page_==11u?0u:page_+1u;show_diagnostic();return;}
    if(state_==LabState::Stopped){
        page_=showing_trace_?((page_+1u)&7u):0u;showing_trace_=true;show_trace(page_);return;
    }
    const bool busy=shared_memory.baseband_ready || shared_memory.baseband_message!=nullptr ||
       shared_memory.request_m4_performance_counter!=0 || shared_memory.m4_panic_msg[0]!=0 || !trace_empty();
    apply(transition(state_,LabEvent::Start,busy));
}
void M4LabView::stop(){
    if(state_==LabState::Error)return;
    apply(transition(state_,LabEvent::Stop));
}
void M4LabView::sample(){
    const uint32_t now=chTimeNow();
    if(now-last_<MS2ST(250))return;
    last_=now;
    if(state_==LabState::Error||showing_trace_)return;
    size_t heap=0;chHeapStatus(nullptr,&heap);
    render(v4,chCoreStatus());render(v5,heap);
    if(!owned_||(state_!=LabState::Wait&&state_!=LabState::Live))return;
    // Sequential volatile observations, not an atomic multi-field snapshot.
    RawSample s{};
    s.mode=shared_memory.request_m4_performance_counter;
    s.core=shared_memory.m4_heap_usage;
    s.words=shared_memory.m4_stack_usage;
    s.cpu=shared_memory.m4_performance_counter;
    s.ready=shared_memory.baseband_ready?1u:0u;
    s.panic=static_cast<uint8_t>(shared_memory.m4_panic_msg[0]);
    const uint32_t elapsed=now-started_at_;
    const auto d=decide(state_,s,elapsed>=MS2ST(5000));
    diag_.observe(state_,s,elapsed,d);
    apply(transition(state_,d.event));
    if(d.event==LabEvent::SampleValid){
        render(v0,s.core);render(v1,s.words*4u);render(v2,s.cpu);render(v3,1);
    }
}
void initialize_app(NavigationView& nav){nav.push<M4LabView>();}
}
extern "C" {
__attribute__((section(".external_app.app_neptun_ui_lab.application_information"),used))
application_information_t _application_information_neptun_ui_lab={
    (uint8_t*)0,ui::external_app::neptun_ui_lab::initialize_app,
    CURRENT_HEADER_VERSION,VERSION_MD5,"NEPTUN F6-F1",
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v,app_location_t::UTILITIES,-1,{'N','M','E','2'},0
};
}
