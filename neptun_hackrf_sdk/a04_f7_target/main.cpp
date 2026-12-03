// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_painter.hpp"
#include "theme.hpp"
#include "ui_navigation.hpp"
#include "external_app.hpp"
#include "event_m0.hpp"
#include "baseband_api.hpp"
#include "portapack_shared_memory.hpp"
#include "ch.h"
#include "file.hpp"
#include "portapack.hpp"
#include "radio.hpp"
#include "portapack_persistent_memory.hpp"
#include <stdint.h>
#include <stddef.h>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cmath>
#include <complex>
static_assert(CH_DBG_ENABLED,"fail-stop must not compile out");
namespace ui::external_app::neptun_ui_lab {
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "profile_reader.hpp"
#include "snapshot.hpp"
#include "channel_config.hpp"
#include "config_wire.hpp"
#include "measurement.hpp"
#include "calibration.hpp"
#include "measurement_export.hpp"
#include "range_capture.hpp"
#include "range_export.hpp"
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
// Offline data uses validated, fixed snapshots. Synthetic frames retain their distinct path.
// Bounded Hz-to-kHz rounding without a new 64-bit division import.
static uint32_t marker_khz(uint64_t hz){
    hz+=500;uint32_t q=0,r=0;
    for(int bit=33;bit>=0;--bit){
        r=(r<<1u)|unsigned((hz>>bit)&1u);
        if(r>=1000u){r-=1000u;if(bit<32)q|=uint32_t(1u)<<bit;}
    }
    return q;
}
static void axis_hz(char* line,uint64_t hz,const char* prefix){
    char digits[20];for(auto& d:digits)d='0';
    for(int bit=63;bit>=0;--bit){
        unsigned carry=static_cast<unsigned>((hz>>bit)&1u);
        for(int j=19;j>=0;--j){unsigned v=static_cast<unsigned>(digits[j]-'0')*2u+carry;carry=v>=10u?1u:0u;digits[j]=static_cast<char>('0'+v-carry*10u);}
    }
    unsigned n=0;while(*prefix&&n<6)line[n++]=*prefix++;
    unsigned j=0;while(j<19&&digits[j]=='0')++j;
    for(;j<20;++j)line[n++]=digits[j];
    line[n++]=' ';line[n++]='H';line[n++]='z';line[n]=0;
}
class SpectrumPlot final:public Widget {
public:
    SpectrumPlot(){set_parent_rect({4,32,232,166});}
    void configure(const neptun_profile::Profile& profile,unsigned page){
        profile_=&profile;count_=profile.count?profile.count:2u;page_=page<count_/4u+(count_%4u!=0)?page:0u;
        file_data_=false;live_data_=false;detail_=false;selected_=page_*4u;clear();
    }
    void set_channel(const neptun_config::Channel& c){channel_=c;clear();}
    void set_full_peak(uint32_t khz,uint8_t level){peak_khz_=khz;peak_level_=level;set_dirty();}
    void configure_live(const neptun_profile::Profile& profile){
        configure(profile,0);count_=1;page_=0;selected_=0;detail_=true;live_data_=true;set_dirty();
    }
    void set_file(const neptun_profile::Profile& profile,const uint8_t* data){
        configure(profile,0);file_data_=true;
        for(unsigned i=0;i<count_;++i){
            const uint8_t* bars=neptun_snapshot::bars_at(data,i);
            for(unsigned k=0;k<128;++k)slots_[i].bars[k]=bars[k];
            slots_[i].valid=true;slots_[i].old=false;
        }
        set_dirty();
    }
    void next_page(){if(detail_){detail_=false;page_=selected_/4u;set_dirty();}else if(count_>4){page_=page_?0u:1u;selected_=page_*4u;set_dirty();}}
    void toggle_detail(){if(file_data_){detail_=!detail_;if(detail_)selected_=page_*4u;else page_=selected_/4u;set_dirty();}}
    void next_detail(){if(file_data_&&detail_&&count_){selected_=(selected_+1)%count_;set_dirty();}}
    unsigned page() const {return page_;}
    void update(const neptun_spectrum::Frame& f,uint32_t now){
        if(file_data_||!count_||!f.seq)return;
        auto& c=slots_[(f.seq-1u)%count_];
        for(unsigned i=0;i<128;++i)c.bars[i]=f.bars[i];
        c.tick=now;c.valid=true;c.old=false;set_dirty();
    }
    void refresh(uint32_t now){
        if(file_data_||live_data_)return;
        for(auto& c:slots_)if(c.valid&&!c.old&&now-c.tick>=MS2ST(4000)){c.old=true;set_dirty();}
    }
    void clear(){peak_level_=0;for(auto& c:slots_){c.valid=false;c.old=false;}set_dirty();}
    void paint(Painter& p) override {
        const auto r=screen_rect();const int ox=r.left(),oy=r.top();
        if(r.width()<232||r.height()<166)return;
        p.fill_rectangle(r,Color::black());
        if(!profile_||!count_)return;
        const Style label{style().font,Color::black(),Color::white()};
        const Style stale{style().font,Color::black(),Color::yellow()};
        const unsigned first=detail_?selected_:page_*4u;
        unsigned shown=detail_?1u:count_-first;if(shown>4)shown=4;
        if(!shown)return;
        const int row_h=166/int(shown);
        for(unsigned i=0;i<shown;++i){
            const unsigned index=first+i;const int y=int(i)*row_h;
            char name[23]{};
            if(live_data_){name[0]='R';name[1]='X';name[2]=' ';name[3]='C';name[4]='8';}
            else if(profile_->count)neptun_profile::display_name(profile_->bands[index].name,name,sizeof name);
            else {name[0]='D';name[1]='E';name[2]='M';name[3]='O';name[4]=' ';name[5]=char('A'+index);}
            const auto& c=slots_[index];
            neptun_measure::Stats ms{};
            const bool wide=live_data_&&neptun_config::wide(channel_);
            const bool measured=live_data_&&c.valid&&!c.old&&(wide||neptun_measure::analyze(c.bars,ms,channel_));
            if(measured&&peak_level_){
                char pk[]="PK 0000.000M -00dBFS";
                neptun_measure::format_full_peak(peak_khz_,peak_level_,pk);
                p.draw_string(Point{ox+1,oy+y},stale,std::string_view{pk});
            }else if(measured){
                p.draw_string(Point{ox+1,oy+y},stale,"PK --- / FLOOR");
            }else p.draw_string(Point{ox+1,oy+y},label,std::string_view{name});
            p.draw_string(Point{ox+184,oy+y},c.valid&&!c.old?label:stale,c.valid?(live_data_?(wide?"SWP":"RX"):(file_data_?"FILE":(c.old?"OLD":"SYN"))):"---");
            const int top=y+16,h=detail_?106:row_h-18;
            if(detail_&&(file_data_||live_data_)){
                // A step trace does not invent intermediate bins.
                p.draw_rectangle(Rect{ox+32,oy+top,200,h},Color::grey());
                p.draw_string(Point{ox+1,oy+top},label,"0");
                const unsigned depth=live_data_?channel_.depth:80u;
                for(unsigned g=1;g<=4;++g){
                    const unsigned db=g*depth/4u;char tick[4];
                    tick[0]='-';tick[1]=char('0'+db/10u);tick[2]=char('0'+db%10u);tick[3]=0;
                    const int ty=g==4?top+90:top+1+int(g*103u/4u)-7;
                    p.draw_string(Point{ox+1,oy+ty},label,std::string_view{tick});
                }
                for(unsigned g=1;g<4;++g){
                    const int gy=top+1+int(g*103u/4u);
                    p.draw_hline(Point{ox+33,oy+gy},198,Color::grey());
                    p.draw_vline(Point{ox+33+int(g*198u/4u),oy+top+1},104,Color::grey());
                }
                if(!c.valid||c.old)continue;
                int px=0,py=0;bool prior=false;
                for(unsigned k=0;k<128;++k){
                    if(live_data_&&!wide&&!neptun_config::included(channel_,k))continue;
                    const int x=live_data_&&!wide?33+int(neptun_config::xpixel(channel_,k)):33+int(k*197u/127u);
                    const unsigned db=80u-c.bars[k];
                    const int v=top+1+int((db>depth?depth:db)*103u/depth);
                    if(prior){
                        if(x>px)p.draw_hline(Point{ox+px,oy+py},x-px,Color::cyan());
                        const int lo=py<v?py:v,hi=py>v?py:v;
                        p.draw_vline(Point{ox+x,oy+lo},hi-lo+1,Color::cyan());
                    }else p.draw_vline(Point{ox+x,oy+v},1,Color::cyan());
                    px=x;py=v;prior=true;
                }
                if(measured&&peak_level_){
                    const int mx=33+int((peak_khz_-channel_.start_khz)*197u/(channel_.stop_khz-channel_.start_khz));
                    const unsigned db=80u-peak_level_;
                    const int my=top+1+int((db>depth?depth:db)*103u/depth);
                    const int marker_top=my>top+7?my-6:top+1;
                    p.draw_vline(Point{ox+mx,oy+marker_top},6,Color::yellow());
                }
            }else{
                p.draw_rectangle(Rect{ox,oy+top,232,h},Color::grey());
                if(!c.valid||c.old||h<=2)continue;
                p.draw_vline(Point{ox+116,oy+top+1},h-2,Color::grey());
                for(unsigned k=0;k<128;++k){
                    const int x=1+int(k*230u/128u);
                    const int v=int(c.bars[k])*(h-2)/80;
                    if(v)p.draw_vline(Point{ox+x,oy+top+h-1-v},v,Color::cyan());
                }
            }
            if(detail_&&live_data_){
                if(measured){
                    char range[]="0000.000..0000.000M";
                    char summary[]="M -00 L -00 R -00 D+00";
                    neptun_measure::format_range(range,channel_);
                    neptun_measure::format_summary(ms,summary);
                    p.draw_string(Point{ox+1,oy+126},label,std::string_view{range});
                    if(wide)p.draw_string(Point{ox+1,oy+144},label,"SWEEP NOMINAL / UNCAL");
                    else p.draw_string(Point{ox+1,oy+144},label,std::string_view{summary});
                }else{
                    p.draw_string(Point{ox+1,oy+126},label,"NO CURRENT FRAME");
                    p.draw_string(Point{ox+1,oy+144},label,"NOMINAL / UNCAL");
                }
            }else if(detail_&&file_data_){
                char axis[30];
                axis_hz(axis,profile_->bands[index].start,"START ");
                p.draw_string(Point{ox+1,oy+126},label,std::string_view{axis});
                axis_hz(axis,profile_->bands[index].stop,"STOP  ");
                p.draw_string(Point{ox+1,oy+144},label,std::string_view{axis});
            }
        }
    }
private:
    neptun_config::Channel channel_{};
    uint32_t peak_khz_{0};uint8_t peak_level_{0};
    struct Slot{uint8_t bars[128]{};uint32_t tick{};bool valid{},old{};};
    Slot slots_[neptun_profile::max_bands]{};
    const neptun_profile::Profile* profile_{nullptr};
    unsigned count_{0},page_{0},selected_{0};
    bool file_data_{false},live_data_{false},detail_{false};
};
class M4LabView final : public View {
public:
    explicit M4LabView(NavigationView& nav);
    M4LabView(const M4LabView&)=delete;
    M4LabView& operator=(const M4LabView&)=delete;
    ~M4LabView() override {shutdown_owned();release_range();}
    std::string title() const override {return "A04-F7 DEV";}
    void focus() override {if(offline_)detail_button.focus();else if(preview_)start_button.focus();else load_.focus();}
private:
    LabState state_{LabState::Cold};
    bool owned_{false};
    Diagnostic diag_{};
    uint32_t seq_{0},last_frame_at_{0},gaps_{0};
    bool preview_{false},offline_{false},live_mode_{false};
    bool live_running_{false},live_quiet_{false},rx_enabled_{false};
    uint32_t live_request_{0};
    rf::Frequency saved_center_{0};
    uint32_t saved_rate_{0},saved_bandwidth_{0};
    ReceiverModel::Mode saved_mode_{ReceiverModel::Mode::SpectrumAnalysis};
    uint8_t saved_lna_{0},saved_vga_{0};
    bool saved_amp_{false};
    void capture_live();
    void disable_live_radio();
    void live_fault();
    static constexpr uint32_t live_fs=20000000u;
    neptun_config::Channel channel_{},captured_config_{},draft_{};
    neptun_spectrum::Frame captured_{};
    uint8_t captured_bins_[2048]{};
    neptun_range::Plan range_plan_{};
    neptun_range::Snapshot range_{};
    uint8_t* range_bins_{nullptr};
    void release_range();
    bool prepare_range();
    bool tune_checked(int64_t center);
    neptun_cal::Reference reference_{},draft_ref_{};
    neptun_cal::Diagnostic captured_diag_{};
    neptun_cal::Calibration calibration_{};
    uint32_t applied_rate_{0};
    bool captured_valid_{false},setup_{false};
    unsigned edit_field_{0},file_no_{0};
    void setup_open();
    void setup_refresh();
    void setup_close();
    void cycle_step();
    void cancel_setup();
    void change_setting(int d);
    void save_measurement();
    Text setup_title{{4,0,232,16},"SETUP / RF OFF"};
    Text setup_row{{4,24,232,16},"START"};
    Text setup_value{{4,48,232,16},"---"};
    Text setup_range{{4,64,232,16},"---"};
    Text setup_info{{4,88,232,16},"20 MS/s FFT256"};
    Text setup_result{{4,112,232,16},""};
    Button setup_step{{4,128,232,22},"STEP / NEXT DIGIT"};
    Button setup_next{{4,152,232,30},"NEXT PARAMETER"};
    Button setup_minus{{4,186,112,34},"-"};
    Button setup_plus{{124,186,112,34},"+"};
    Button setup_done{{4,234,112,26},"APPLY"};
    Button setup_cancel{{4,264,232,26},"CANCEL"};
    Button setup_save{{124,234,112,26},"SAVE CSV"};
    Button setup_button{{4,264,112,26},"SETUP"};
    const char* live_block_reason() const;
    void measure_live();
    void stop_live();
    SpectrumPlot plot{};
    Text preview_header{{4,0,232,16},"SYNTH PREVIEW"};
    Text frame_line{{4,16,232,16},"NO FRAME"};
    Button page_button{{4,264,112,26},"PAGE"};
    Button detail_button{{4,234,112,26},"DETAIL"};
    Button next_detail_button{{124,234,112,26},"NEXT"};
    void load_snapshot();
    void enter_preview();
    void visibility(bool diagnostic);
    bool channel_empty() const;
    void accept_frame(uint32_t now);
    void show_frame(uint32_t fft_ticks);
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
    Text l0{{4,0,152,16},"M4 CORE BYTES"};
    Text v0{{168,0,68,16},"------"};
    Text l1{{4,16,152,16},"M4 STACK FREE"};
    Text v1{{168,16,68,16},"------"};
    Text l2{{4,32,152,16},"M4 CPU PCT"};
    Text v2{{168,32,68,16},"------"};
    Text l3{{4,48,152,16},"M4 READY"};
    Text v3{{168,48,68,16},"------"};
    Text l4{{4,64,152,16},"M0 CORE BYTES"};
    Text v4{{168,64,68,16},"------"};
    Text l5{{4,80,152,16},"M0 HEAP BYTES"};
    Text v5{{168,80,68,16},"------"};
    Text status{{4,200,232,16},"F4 COLD BOOT ONLY"};
    Text note{{4,216,232,16},"START TO ARM"};
    Button start_button{{4,234,112,26},"START"};
    Button stop_button{{124,234,112,26},"STOP"};
    Button exit_button{{124,264,112,26},"EXIT"};
    MessageHandlerRegistration frame_handler{Message::ID::DisplayFrameSync,[this](const Message* const){sample();}};
    neptun_profile::Profile active_{},candidate_{};
    unsigned slot_=1,active_slot_=0,index_=0;
    Text mode_{{4,0,232,16},"PROFILE VIEW / RF OFF"};
    Text slot_text_{{4,20,232,16},"SELECT FILE 01"};
    Text profile_name_{{4,44,232,16},"No active profile"};
    Text band_name_{{4,64,232,16},"No active band"};
    Text start_text_{{4,88,232,16},"START Hz"};
    Text stop_text_{{4,108,232,16},"STOP  Hz"};
    Text status_{{4,132,232,16},"LOAD TO PREVIEW"};
    Button prev_{{4,152,72,28},"FILE -"};
    Button next_{{84,152,72,28},"FILE +"};
    Button load_{{164,152,72,28},"LOAD"};
    Button prev_band_{{4,186,112,28},"BAND -"};
    Button next_band_{{124,186,112,28},"BAND +"};
    Button dsp_{{4,220,112,30},"LIVE RX"};
    Button data_{{124,220,112,30},"DATA VIEW"};
    Button exit_{{4,256,232,30},"EXIT"};
    void show_slot(){
        char line[]="FILE 01 / ACTIVE --";
        line[6]=static_cast<char>('0'+slot_);
        if(active_slot_){line[17]='0';line[18]=static_cast<char>('0'+active_slot_);}
        slot_text_.set(std::string_view{line,sizeof(line)-1});
    }
    static void show_hz(Text& t,uint64_t hz,const char* prefix){
        // 20-digit unsigned decimal using shift/add; avoid new printf or 64-bit divide import.
        char digits[20];for(auto& d:digits)d='0';
        for(int bit=63;bit>=0;--bit){
            unsigned carry=static_cast<unsigned>((hz>>bit)&1u);
            for(int j=19;j>=0;--j){
                unsigned v=static_cast<unsigned>(digits[j]-'0')*2u+carry;
                carry=v>=10u?1u:0u;digits[j]=static_cast<char>('0'+v-carry*10u);
            }
        }
        char line[29];unsigned n=0;
        while(*prefix&&n<6)line[n++]=*prefix++;
        unsigned j=0;while(j<19&&digits[j]=='0')++j;
        for(;j<20;++j)line[n++]=digits[j];
        line[n++]=' ';line[n++]='H';line[n++]='z';
        t.set(std::string_view{line,n});
    }
    void show_band(){
        if(!active_.count)return;
        char pname[29],bname[29];
        neptun_profile::display_name(active_.name,pname,sizeof pname);
        neptun_profile::display_name(active_.bands[index_].name,bname,sizeof bname);
        profile_name_.set(std::string_view{pname});
        band_name_.set(std::string_view{bname});
        show_hz(start_text_,active_.bands[index_].start,"START ");
        show_hz(stop_text_,active_.bands[index_].stop,"STOP  ");
        char status[]="BAND 1/8 / PREVIEW";
        status[5]=static_cast<char>('1'+index_);
        status[7]=static_cast<char>('0'+active_.count);
        status_.set(std::string_view{status,sizeof(status)-1});
    }
    void load(){load_file(false);}
    void load_file(bool snapshot);
};
M4LabView::M4LabView(NavigationView& nav){
    add_children({&l0,&v0,&l1,&v1,&l2,&v2,&l3,&v3,&l4,&v4,&l5,&v5,&preview_header,&frame_line,&plot,&status,&note,&start_button,&stop_button,&page_button,&exit_button,&detail_button,&next_detail_button,
                  &mode_,&slot_text_,&profile_name_,&band_name_,&start_text_,&stop_text_,&status_,
                  &prev_,&next_,&load_,&prev_band_,&next_band_,&dsp_,&data_,&exit_,
                  &setup_title,&setup_row,&setup_value,&setup_range,&setup_info,&setup_result,&setup_step,&setup_next,&setup_minus,&setup_plus,&setup_done,&setup_cancel,&setup_save,&setup_button});
    prev_.on_select=[this](Button&){slot_=slot_==1?8:slot_-1;show_slot();};
    next_.on_select=[this](Button&){slot_=slot_==8?1:slot_+1;show_slot();};
    load_.on_select=[this](Button&){load();};
    prev_band_.on_select=[this](Button&){if(active_.count){index_=index_?index_-1:active_.count-1;show_band();}};
    next_band_.on_select=[this](Button&){if(active_.count){index_=(index_+1)%active_.count;show_band();}};
    dsp_.on_select=[this](Button&){enter_preview();};
    data_.on_select=[this](Button&){load_snapshot();};
    detail_button.on_select=[this](Button&){plot.toggle_detail();};
    next_detail_button.on_select=[this](Button&){plot.next_detail();};
    exit_.on_select=[&nav](Button&){nav.pop();};
    page_button.on_select=[this](Button&){if(state_!=LabState::Error)plot.next_page();};
    setup_button.on_select=[this](Button&){setup_open();};
    setup_step.on_select=[this](Button&){cycle_step();};
    setup_cancel.on_select=[this](Button&){cancel_setup();};
    setup_next.on_select=[this](Button&){edit_field_=(edit_field_+1u)%15u;setup_refresh();};
    setup_minus.on_select=[this](Button&){change_setting(-1);};
    setup_plus.on_select=[this](Button&){change_setting(1);};
    setup_done.on_select=[this](Button&){setup_close();};
    setup_save.on_select=[this](Button&){save_measurement();};
    show_slot();visibility(false);
    start_button.on_select=[this](Button&){start();};
    stop_button.on_select=[this](Button&){stop();};
    exit_button.on_select=[this,&nav](Button&){if(state_!=LabState::Error)nav.pop();};
}
void M4LabView::visibility(bool diagnostic){
    const bool config=!preview_;
    mode_.hidden(!config);slot_text_.hidden(!config);profile_name_.hidden(!config);band_name_.hidden(!config);
    start_text_.hidden(!config);stop_text_.hidden(!config);status_.hidden(!config);
    prev_.hidden(!config);next_.hidden(!config);load_.hidden(!config);prev_band_.hidden(!config);
    next_band_.hidden(!config);dsp_.hidden(!config);data_.hidden(!config);exit_.hidden(!config);
    l0.hidden(!diagnostic);v0.hidden(!diagnostic);l1.hidden(!diagnostic);v1.hidden(!diagnostic);
    l2.hidden(!diagnostic);v2.hidden(!diagnostic);l3.hidden(!diagnostic);v3.hidden(!diagnostic);
    l4.hidden(!diagnostic);v4.hidden(!diagnostic);l5.hidden(!diagnostic);v5.hidden(!diagnostic);
    preview_header.hidden(config||diagnostic);frame_line.hidden(config||diagnostic);plot.hidden(config||diagnostic);
    status.hidden(config);note.hidden(config);start_button.hidden(config||offline_);stop_button.hidden(config||offline_);
    detail_button.hidden(config||!offline_);next_detail_button.hidden(config||!offline_);
    page_button.hidden(config||diagnostic||live_mode_);exit_button.hidden(config);
    setup_button.hidden(config||diagnostic||!live_mode_||setup_);
    setup_title.hidden(!setup_);setup_row.hidden(!setup_);setup_value.hidden(!setup_);
    setup_range.hidden(!setup_);setup_info.hidden(!setup_);setup_result.hidden(!setup_);setup_next.hidden(!setup_);
    setup_step.hidden(!setup_);setup_cancel.hidden(!setup_);
    setup_minus.hidden(!setup_);setup_plus.hidden(!setup_);setup_done.hidden(!setup_);setup_save.hidden(!setup_);
    if(setup_){
        preview_header.hidden(true);frame_line.hidden(true);plot.hidden(true);
        status.hidden(true);note.hidden(true);start_button.hidden(true);stop_button.hidden(true);exit_button.hidden(true);
    }
    set_dirty();
}
void M4LabView::load_snapshot(){load_file(true);}
__attribute__((noipa)) void M4LabView::load_file(bool snapshot){
    if(snapshot&&(preview_||!active_slot_||!active_.count)){status_.set("LOAD PROFILE FIRST");return;}
    // Keep the exact qualified literal-array idiom; both names are 42 UTF-16 code units.
    char16_t filename[]=u"/NEPTUN/MULTIBAND/PROFILES/profile_01.json";
    static_assert(sizeof(filename)/sizeof(filename[0])==43,"filename extent");
    filename[35]=u'0';filename[36]=static_cast<char16_t>(u'0'+(snapshot?active_slot_:slot_));
    if(snapshot){filename[38]=u'n';filename[39]=u's';filename[40]=u'p';filename[41]=u'1';}
    File file;
    if(file.open(std::filesystem::path{static_cast<const char16_t*>(filename)})){
        if(snapshot)status_.set("DATA OPEN ERROR");else status_.set("FILE OPEN ERROR");return;
    }
    const auto length=file.size();
    if(snapshot){
        if(length!=neptun_snapshot::size_for(active_.count)){status_.set("DATA SIZE ERROR");return;}
    }else if(!length||length>neptun_profile::max_file){status_.set("FILE SIZE ERROR");return;}
    auto* raw=static_cast<char*>(chHeapAlloc(nullptr,static_cast<size_t>(length)));
    if(!raw){if(snapshot)status_.set("DATA NO MEMORY");else status_.set("PROFILE NO MEMORY");return;}
    const auto read=file.read(raw,length);
    const bool complete=read&&*read==length;
    bool valid=false;
    if(complete){
        if(snapshot){
            const auto* bytes=reinterpret_cast<const uint8_t*>(raw);
            valid=neptun_snapshot::validate(bytes,static_cast<size_t>(length),active_);
            if(valid)plot.set_file(active_,bytes);
        }else valid=neptun_profile::Reader(raw,static_cast<size_t>(length)).parse(candidate_);
    }
    chHeapFree(raw);
    if(!complete){if(snapshot)status_.set("DATA READ ERROR");else status_.set("FILE READ ERROR");return;}
    if(!valid){if(snapshot)status_.set("DATA INVALID");else status_.set("INVALID PROFILE");return;}
    if(!snapshot){active_=candidate_;active_slot_=slot_;index_=0;show_slot();show_band();return;}
    offline_=true;preview_=true;
    preview_header.set("FILE DATA / OFFLINE");
    frame_line.set("RELATIVE POWER dBFS");
    status.set("SNAPSHOT OK");
    note.set("DETAIL / PAGE / EXIT");
    visibility(false);detail_button.focus();
}
const char* M4LabView::live_block_reason() const {
    if(shared_memory.m4_panic_msg[0]!=0)return "BLOCK: M4 PANIC";
    if(shared_memory.baseband_ready!=owned_)return "BLOCK: M4 READY";
    if(shared_memory.baseband_message!=nullptr)return "BLOCK: IPC BUSY";
    if(shared_memory.request_m4_performance_counter!=0)return "BLOCK: M4 MODE";
    if(!owned_&&!channel_empty())return "BLOCK: IPC NOT EMPTY";
    if(portapack::get_antenna_bias())return "BLOCK: BIAS ON";
    if(portapack::persistent_memory::config_converter())return "BLOCK: CONVERTER ON";
    if(portapack::persistent_memory::config_freq_rx_correction()!=0)return "BLOCK: RX CORRECTION";
    return nullptr;
}
void M4LabView::enter_preview(){
    if(preview_)return;
    if(const auto* why=live_block_reason()){status_.set(why);return;}
    preview_=true;live_mode_=true;plot.configure_live(active_);plot.set_channel(channel_);
    show_hz(preview_header,neptun_config::center(channel_),"NOM CF");
    frame_line.set("RELATIVE POWER dBFS");
    status.set("BENCH / RF OFF");note.set("START / EXIT");
    visibility(false);start_button.focus();
}
void M4LabView::release_range(){
    range_.abort();
    if(range_bins_){chHeapFree(range_bins_);range_bins_=nullptr;}
}
bool M4LabView::prepare_range(){
    release_range();
    auto cfg=channel_;cfg.start_khz=0;cfg.stop_khz=20000;
    // Central 10MHz is nominal bench policy, not a measured usable passband.
    const neptun_range::Request r{int64_t(channel_.start_khz)*1000,
                                  int64_t(channel_.stop_khz)*1000,10000000u};
    if(!neptun_range::make_plan(r,cfg,range_plan_))return false;
    const auto need=neptun_range::required_bins(range_plan_);
    if(!need||need>16384u)return false;
    range_bins_=static_cast<uint8_t*>(chHeapAlloc(nullptr,need));
    if(!range_bins_)return false;
    if(!range_.begin(range_plan_,range_bins_,need,false)){release_range();return false;}
    return true;
}
bool M4LabView::tune_checked(int64_t center){
    auto& rx=portapack::receiver_model;
    rx.set_target_frequency(center);
    // Programming status and model readback; no independent LO measurement.
    if(!radio::set_tuning_frequency(center,false)||rx.target_frequency()!=center||rx.sampling_rate()!=live_fs)return false;
    applied_rate_=rx.sampling_rate();
    return true;
}
void M4LabView::measure_live(){
    if(live_running_||setup_||state_==LabState::Error||!neptun_config::valid_request(channel_))return;
    if(const auto* why=live_block_reason()){
        status.set(why);note.set("RF OFF / EXIT");return;
    }
    captured_valid_=false;release_range();plot.clear();
    const bool wide=neptun_config::wide(channel_);
    if(wide&&(reference_.enabled||!prepare_range())){
        status.set("RANGE SETUP / MEM ERROR");note.set("REF OFF / RETRY");return;
    }
    auto& rx=portapack::receiver_model;
    saved_rate_=rx.sampling_rate();
    saved_bandwidth_=rx.baseband_bandwidth();
    saved_mode_=rx.modulation();
    saved_lna_=rx.lna();saved_vga_=rx.vga();
    saved_amp_=rx.rf_amp();saved_center_=rx.target_frequency();
    const auto center=wide?range_plan_.first_center:neptun_config::center(channel_);
    rx.set_target_frequency(center);
    if(rx.target_frequency()!=center){
        rx.set_target_frequency(saved_center_);
        release_range();status.set("RX TUNE SET ERROR");note.set("RF OFF / EXIT");return;
    }
    if(!owned_){
        baseband::run_image(portapack::spi_flash::image_tag_t{'N','M','E','2'});
        owned_=true;live_quiet_=true;
    }
    rx.set_modulation(ReceiverModel::Mode::SpectrumAnalysis);
    rx.set_sampling_rate(live_fs);rx.set_baseband_bandwidth(12000000u);
    rx.set_rf_amp(channel_.amp!=0);rx.set_lna(channel_.lna);rx.set_vga(channel_.vga);rx.set_hidden_offset(0);
    rx.enable();rx_enabled_=true;
    if(!tune_checked(center)){
        disable_live_radio();release_range();status.set("RX TUNE API ERROR");note.set("RF OFF / START");return;
    }
    chThdSleepMilliseconds(20);
    live_running_=true;state_=LabState::Live;
    status.set("RX RUNNING");note.set("STOP / EXIT");
    last_=chTimeNow();
    capture_live();
}
void M4LabView::disable_live_radio(){
    live_running_=false;
    if(!rx_enabled_)return;
    auto& rx=portapack::receiver_model;
    rx.disable();rx_enabled_=false;
    rx.set_target_frequency(saved_center_);
    rx.set_modulation(saved_mode_);rx.set_sampling_rate(saved_rate_);
    rx.set_baseband_bandwidth(saved_bandwidth_);rx.set_rf_amp(saved_amp_);
    rx.set_lna(saved_lna_);rx.set_vga(saved_vga_);
}
void M4LabView::live_fault(){
    disable_live_radio();
    live_quiet_=false;state_=LabState::Error;
    status.set("RX OWNERSHIP FAULT");note.set("POWER OFF");
    chDbgPanic("NEPTUN RX OWNERSHIP");
}
void M4LabView::capture_live(){
    if(!live_running_)return;
    const unsigned n=neptun_config::fft_size(channel_);
    const unsigned count=n/128u;
    if(!owned_||!live_quiet_||live_request_>UINT32_MAX-count||live_block_reason()){
        live_fault();return;
    }
    captured_valid_=false;
    const bool wide=neptun_config::wide(channel_);
    neptun_range::Tile tile{};
    unsigned tile_index=0;
    if(wide){
        tile_index=range_.accepted_tiles();
        if(range_.state()!=neptun_range::State::Collecting||!neptun_range::tile(range_plan_,tile_index,tile)){
            disable_live_radio();release_range();state_=LabState::Stopped;status.set("RANGE PLAN ERROR");return;
        }
        if(tile_index){
            if(!tune_checked(tile.center)){disable_live_radio();release_range();state_=LabState::Stopped;status.set("RANGE TUNE ERROR");note.set("RF OFF / START");return;}
            chThdSleepMilliseconds(20);
        }
    }
    neptun_spectrum::Frame page{};
    auto result=neptun_rx_result::Status::Invalid;
    bool complete=true;
    const uint32_t first=live_request_+1u;
    for(unsigned i=0;i<count;++i){
        ++live_request_;
        const neptun_config_wire::Request r{channel_.hann,channel_.fft_shift,channel_.average,uint8_t(i)};
        if(!neptun_config_wire::publish(shared_memory.bb_data.data,live_request_,r)){live_fault();return;}
        live_quiet_=false;
        baseband::spectrum_streaming_start();
        result=neptun_rx_result::read(shared_memory.bb_data.data,live_request_);
        live_quiet_=shared_memory.baseband_ready&&shared_memory.baseband_message==nullptr&&
            !shared_memory.m4_panic_msg[0]&&neptun_rx_result::quiescent(result);
        if(!live_quiet_){live_fault();return;}
        if(result!=neptun_rx_result::Status::Complete||
           !neptun_spectrum::read(shared_memory.bb_data.data,page)||page.seq!=live_request_||
           (i&&(page.tick!=captured_.tick||page.fft_ticks!=captured_.fft_ticks))){
            complete=false;break;
        }
        if(!i){captured_.seq=first;captured_.tick=page.tick;captured_.fft_ticks=page.fft_ticks;}
        for(unsigned k=0;k<128;++k)captured_bins_[i*128u+k]=page.bars[k];
    }
    if(complete&&wide){
        neptun_range::Evidence e{};
        e.index=tile_index;e.programmed_center=tile.center;
        e.qualified_low=tile.center-range_plan_.width/2;e.qualified_high=tile.center+range_plan_.width/2;
        e.rate=applied_rate_;e.first_seq=first;e.last_seq=live_request_;e.tick=captured_.tick;
        e.cfg=range_plan_.cfg;e.tune_ok=true;e.complete=true;e.coverage_qualified=false;
        if(range_.accept(e,captured_bins_,n)){
            if(!range_.ready()){status.set("SWEEP / NOMINAL");note.set("STOP TO CANCEL");return;}
            for(unsigned k=0;k<128;++k)captured_.bars[k]=range_.display()[k];
            plot.set_full_peak(marker_khz(uint64_t(range_.peak_hz())),range_.peak_level());
            captured_config_=channel_;captured_valid_=true;
            if(seq_!=UINT32_MAX)++seq_;
            plot.update(captured_,chTimeNow());show_frame(captured_.fft_ticks);
            disable_live_radio();state_=LabState::Stopped;
            status.set("SWEEP DONE / RF OFF");note.set("SETUP / SAVE CSV");return;
        }
        complete=false;
    }
    if(complete){
        const unsigned group=n/128u;
        for(unsigned i=0;i<128;++i){
            uint8_t v=0;
            for(unsigned k=0;k<group;++k)if(captured_bins_[i*group+k]>v)v=captured_bins_[i*group+k];
            captured_.bars[i]=v;
        }
        unsigned peak=0;uint8_t level=0;
        for(unsigned i=0;i<n;++i)
            if(neptun_config::bin_included(channel_,i)&&captured_bins_[i]>level){peak=i;level=captured_bins_[i];}
        plot.set_full_peak(level?neptun_config::bin_khz(channel_,peak):0,level);
        captured_config_=channel_;captured_valid_=true;
        captured_diag_.ref=reference_;captured_diag_.seq=captured_.seq;
        captured_diag_.rate=applied_rate_;captured_diag_.tune_ok=true;
        captured_diag_.peak_hz=level?neptun_config::bin_hz(channel_,peak):0;
        captured_diag_.dbfs=int16_t(int(level)-80);captured_diag_.peak_valid=level!=0;
        if(seq_!=UINT32_MAX)++seq_;
        plot.update(captured_,chTimeNow());show_frame(captured_.fft_ticks);
        status.set("RX RUNNING");
        int dbm10=0;
        if(calibration_.estimate10(channel_,captured_diag_,dbm10)){
            char line[]="CAL -000.0 dBm";
            neptun_cal::format_dbm10(dbm10,line);note.set(std::string_view{line});
        }else if(reference_.enabled){
            note.set(neptun_cal::near_reference(channel_,captured_diag_)?"REF MATCH / UNCAL":"REF FREQ/LEVEL ERROR");
        }else note.set("STOP / EXIT");
        return;
    }
    if(gaps_!=UINT32_MAX)++gaps_;
    disable_live_radio();release_range();plot.clear();frame_line.set("NO VALID FRAME");
    state_=LabState::Stopped;note.set("RF OFF / START");
    if(result==neptun_rx_result::Status::NoData)status.set("RX NO DATA");
    else if(result==neptun_rx_result::Status::DmaError)status.set("RX DMA ERROR");
    else status.set("RX FRAME INVALID");
}
void M4LabView::stop_live(){
    if(state_==LabState::Error)return;
    disable_live_radio();state_=LabState::Stopped;
    if(neptun_config::wide(channel_)&&!range_.ready()){release_range();captured_valid_=false;plot.clear();}
    status.set("PAUSED / RF OFF");note.set("START / EXIT");
}

void M4LabView::setup_open(){
    if(!live_mode_||state_==LabState::Error)return;
    stop_live();draft_=channel_;draft_ref_=reference_;setup_=true;edit_field_=0;
    setup_row.set_style(Theme::getInstance()->fg_cyan);
    setup_value.set_style(Theme::getInstance()->fg_yellow);
    setup_range.set_style(Theme::getInstance()->fg_cyan);
    setup_result.set("EDIT / APPLY / SAVE");
    setup_refresh();visibility(false);setup_next.focus();
}
void M4LabView::setup_refresh(){
    char range[]="0000.000..0000.000M";
    neptun_measure::format_range(range,draft_);
    setup_range.set(std::string_view{range});
    char step[]="STEP 0000.000 MHz";
    neptun_measure::format_mhz(step+5,draft_.step_khz);
    if(edit_field_==0||edit_field_==1||edit_field_==8||edit_field_==9||edit_field_==12)
        setup_info.set(std::string_view{step});
    else {
        char enbw[]="RBW 000000 Hz";
        unsigned hz=(neptun_config::enbw_millihz(draft_)+500u)/1000u;
        for(int i=9;i>=4;--i){enbw[i]=char('0'+hz%10u);hz/=10u;}
        setup_info.set(std::string_view{enbw});
    }
    unsigned value=0;
    if(edit_field_==0){setup_row.set("1/15 START MHz");value=draft_.start_khz;}
    else if(edit_field_==1){setup_row.set("2/15 STOP MHz");value=draft_.stop_khz;}
    else if(edit_field_==2){setup_row.set("3/15 LNA dB");value=draft_.lna;}
    else if(edit_field_==3){setup_row.set("4/15 VGA dB");value=draft_.vga;}
    else if(edit_field_==4){setup_row.set("5/15 RF AMP");setup_value.set(draft_.amp?"ON":"OFF");return;}
    else if(edit_field_==5){setup_row.set("6/15 WINDOW");setup_value.set(draft_.hann==0?"RECT":draft_.hann==1?"HANN":"FLAT TOP");return;}
    else if(edit_field_==6){setup_row.set("7/15 AVG BLOCKS");value=draft_.average;}
    else if(edit_field_==7){setup_row.set("8/15 SCALE DEPTH dB");value=draft_.depth;}
    else if(edit_field_==8){setup_row.set("9/15 SHIFT START MHz");value=draft_.start_khz;}
    else if(edit_field_==9){setup_row.set("10/15 FREQ STEP MHz");value=draft_.step_khz;}
    else if(edit_field_==10){setup_row.set("11/15 FFT SIZE");value=neptun_config::fft_size(draft_);}
    else if(edit_field_==11){setup_row.set("12/15 REF MODE");setup_value.set(draft_ref_.enabled?"ON / KNOWN CW":"OFF");return;}
    else if(edit_field_==12){setup_row.set("13/15 REF FREQ MHz");value=draft_ref_.khz;}
    else if(edit_field_==13){
        setup_row.set("14/15 REF INPUT dBm");
        char line[]="REF -000.0 dBm";
        neptun_cal::format_dbm10(int(draft_ref_.input_dbm)*10,line);
        setup_value.set(std::string_view{line});return;
    }else{
        setup_row.set("15/15 CAL +ADD -CLR");
        setup_value.set(calibration_.count==2?"2/2 LOCAL CAL":calibration_.count==1?"1/2 POINTS":"0/2 POINTS");
        return;
    }
    if(edit_field_==0||edit_field_==1||edit_field_==8||edit_field_==9||edit_field_==12){
        char digits[]="0000.000 MHz";
        neptun_measure::format_mhz(digits,value);
        setup_value.set(std::string_view{digits});return;
    }
    render(setup_value,value);
}
void M4LabView::cycle_step(){
    if(!setup_||live_running_)return;
    neptun_config::edit_draft(draft_,9,1);
    setup_refresh();
}
void M4LabView::change_setting(int d){
    if(!setup_||live_running_)return;
    if(edit_field_==11)draft_ref_.enabled=!draft_ref_.enabled;
    else if(edit_field_==12)draft_ref_.khz=neptun_config::adjust(draft_ref_.khz,d,draft_.step_khz,0,neptun_config::max_khz);
    else if(edit_field_==13){
        const int v=int(draft_ref_.input_dbm)+(d>0?1:-1);
        if(v>=-120&&v<=-20)draft_ref_.input_dbm=int16_t(v);
    }else if(edit_field_==14){
        if(d<0){calibration_.clear();setup_result.set("CAL CLEARED");}
        else if(captured_valid_&&!neptun_config::wide(channel_)&&neptun_config::same_settings(channel_,draft_)&&neptun_cal::same(reference_,draft_ref_)&&
                calibration_.add(captured_config_,captured_diag_))setup_result.set("CAL POINT ACCEPTED");
        else setup_result.set("CAL POINT REJECTED");
        setup_refresh();return;
    }else neptun_config::edit_draft(draft_,edit_field_,d);
    if(draft_.stop_khz<=draft_.start_khz)setup_result.set("SET STOP > START");
    else if(draft_.stop_khz-draft_.start_khz<neptun_config::min_span)setup_result.set("SPAN MIN 2 MHz");
    else if(draft_.stop_khz-draft_.start_khz>neptun_config::max_request_span)setup_result.set("SPAN MAX 160 MHz");
    else setup_result.set("APPLY TO USE");
    setup_refresh();
}
void M4LabView::setup_close(){
    if(!setup_)return;
    if(!neptun_config::valid_request(draft_)){
        if(draft_.stop_khz<=draft_.start_khz)setup_result.set("SET STOP > START");
        else if(draft_.stop_khz-draft_.start_khz<neptun_config::min_span)setup_result.set("SPAN MIN 2 MHz");
        else if(draft_.stop_khz-draft_.start_khz>neptun_config::max_request_span)setup_result.set("SPAN MAX 160 MHz");
        else setup_result.set("INVALID SETTINGS");
        return;
    }
    if(draft_ref_.enabled&&neptun_config::wide(draft_)){setup_result.set("REF REQUIRES NARROW");return;}
    if(draft_ref_.enabled&&!neptun_cal::valid(draft_ref_,draft_)){setup_result.set("REF OUTSIDE RANGE");return;}
    const bool changed=!neptun_config::same_settings(channel_,draft_)||!neptun_cal::same(reference_,draft_ref_);
    channel_=draft_;reference_=draft_ref_;
    if(changed){release_range();captured_valid_=false;plot.set_channel(channel_);}
    setup_=false;show_hz(preview_header,neptun_config::center(channel_),"CF ");
    if(!captured_valid_)frame_line.set("NO CURRENT FRAME");
    visibility(false);start_button.focus();
}
void M4LabView::cancel_setup(){
    if(!setup_)return;
    draft_=channel_;draft_ref_=reference_;setup_=false;
    visibility(false);start_button.focus();
}
__attribute__((noipa)) void M4LabView::save_measurement(){
    if(setup_&&(!neptun_config::same_settings(channel_,draft_)||!neptun_cal::same(reference_,draft_ref_))){
        setup_result.set("APPLY / START FIRST");return;
    }
    if(!setup_||live_running_||!captured_valid_||(owned_&&!live_quiet_)){
        setup_result.set("NO CURRENT FRAME");return;
    }
    // Explicit operator SAVE only. FA_CREATE_NEW never truncates an existing path.
    const auto parent=f_mkdir(reinterpret_cast<const TCHAR*>(u"/NEPTUN"));
    if(parent!=FR_OK&&parent!=FR_EXIST){setup_result.set("SD DIR ERROR");return;}
    const auto dir=f_mkdir(reinterpret_cast<const TCHAR*>(u"/NEPTUN/MEASUREMENTS"));
    if(dir!=FR_OK&&dir!=FR_EXIST){setup_result.set("SD DIR ERROR");return;}
    FIL file{};
    char16_t filename[]=u"/NEPTUN/MEASUREMENTS/F7_0000.csv";
    FRESULT rc=FR_EXIST;
    // Bounded collision search; every open is exclusive.
    for(unsigned attempt=0;attempt<128&&file_no_<10000u;++attempt,++file_no_){
        unsigned n=file_no_;
        for(int i=27;i>=24;--i){filename[i]=char16_t(u'0'+n%10u);n/=10u;}
        rc=f_open(&file,reinterpret_cast<const TCHAR*>(filename),FA_WRITE|FA_CREATE_NEW);
        if(rc!=FR_EXIST)break;
    }
    if(rc!=FR_OK){setup_result.set(rc==FR_EXIST?"NAME LIMIT / RETRY":"SD OPEN ERROR");return;}
    ++file_no_;
    auto sink=[&file](const char* data,unsigned size){
        UINT written=0;return f_write(&file,data,size,&written)==FR_OK&&written==size;
    };
    const bool complete=neptun_config::wide(captured_config_)?neptun_export::encode_range(sink,range_):
        neptun_export::encode(sink,captured_config_,captured_,captured_bins_,&captured_diag_,&calibration_);
    const auto synced=f_sync(&file);const auto closed=f_close(&file);
    if(!complete||synced!=FR_OK||closed!=FR_OK){setup_result.set("CSV INCOMPLETE");return;}
    char label[]="SAVED F7_0000.csv";
    for(unsigned i=0;i<4;++i)label[9+i]=char(filename[24+i]);
    setup_result.set(std::string_view{label});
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
bool M4LabView::channel_empty() const {
    return neptun_spectrum::empty(shared_memory.bb_data.data);
}
void M4LabView::show_frame(uint32_t fft_ticks){
    char label[]="F000000 T000000 G000000";
    uint32_t n=seq_>999999?999999:seq_;
    uint32_t t=fft_ticks>999999?999999:fft_ticks;
    uint32_t g=gaps_>999999?999999:gaps_;
    for(int k=6;k>=1;--k){
        label[k]=static_cast<char>('0'+n%10u);n/=10u;
        label[k+8]=static_cast<char>('0'+t%10u);t/=10u;
        label[k+16]=static_cast<char>('0'+g%10u);g/=10u;
    }
    frame_line.set(std::string_view{label,sizeof(label)-1});
}
void M4LabView::accept_frame(uint32_t now){
    neptun_spectrum::Frame f{};
    if(!neptun_spectrum::read(shared_memory.bb_data.data,f)||f.seq==seq_)return;
    if(seq_){
        uint32_t delta=f.seq-seq_;
        if(f.seq<seq_)--delta; // producer skips zero on rollover
        if(delta==0||delta>=0x80000000u)return;
        const uint32_t lost=delta-1;
        gaps_=lost>UINT32_MAX-gaps_?UINT32_MAX:gaps_+lost;
    }
    seq_=f.seq;last_frame_at_=now;plot.update(f,now);show_frame(f.fft_ticks);
}
void M4LabView::show_diagnostic(){
    if(page_>=4)return;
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
    if(live_mode_)disable_live_radio();
    if(!owned_)return;
    if(live_mode_&&!live_quiet_){chDbgPanic("NEPTUN RX OWNERSHIP");return;}
    shared_memory.request_m4_performance_counter=0;
    baseband::shutdown();
    neptun_spectrum::barrier();
    if(live_mode_&&(shared_memory.baseband_ready||shared_memory.baseband_message!=nullptr||
        shared_memory.m4_panic_msg[0]!=0||!channel_empty())){
        chDbgPanic("NEPTUN RX EXIT");return;
    }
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
        if(state_!=LabState::Live){clear_m4();if(state_!=LabState::Wait)plot.clear();}
        show_state();
        if(state_==LabState::Error){visibility(true);show_diagnostic();}
    }
}
void M4LabView::start(){
    if(live_mode_){measure_live();return;}
    if(state_==LabState::Error){page_=page_==3u?0u:page_+1u;show_diagnostic();return;}
    if(state_==LabState::Stopped)return;
    const bool busy=shared_memory.baseband_ready || shared_memory.baseband_message!=nullptr ||
       shared_memory.request_m4_performance_counter!=0 || shared_memory.m4_panic_msg[0]!=0 || !channel_empty();
    apply(transition(state_,LabEvent::Start,busy));
}
void M4LabView::stop(){
    if(live_mode_){stop_live();return;}
    if(state_==LabState::Error)return;
    apply(transition(state_,LabEvent::Stop));
}
void M4LabView::sample(){
    if(!preview_||offline_)return;
    if(live_mode_){
        const uint32_t now=chTimeNow();
        if(live_running_&&now-last_>=MS2ST(250)){last_=now;capture_live();}
        return;
    }
    const uint32_t now=chTimeNow();
    if(now-last_<MS2ST(250))return;
    last_=now;
    if(state_==LabState::Error)return;
    plot.refresh(now);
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
    accept_frame(now);
    auto d=decide(state_,s,elapsed>=MS2ST(5000));
    // Do not qualify a valid-looking but stale M4 memory snapshot.
    // Require a first checksummed spectrum and subsequent fresh sequences.
    if(d.event==LabEvent::SampleValid&&(!seq_||now-last_frame_at_>=MS2ST(2000))){
        if(state_==LabState::Live)d={LabEvent::SampleInvalid,Failure::Invalid,32u};
        else if(elapsed>=MS2ST(5000))d={LabEvent::Timeout,Failure::Timeout,32u};
        else d={LabEvent::SampleInvalid,Failure::None,32u};
    }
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
    CURRENT_HEADER_VERSION,VERSION_MD5,"NEPTUN F7 DEV",
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v,app_location_t::UTILITIES,-1,{'N','M','E','2'},0
};
}
