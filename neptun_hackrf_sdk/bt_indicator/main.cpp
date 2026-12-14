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
#include "audio.hpp"
#include "lpc43xx_cpp.hpp"
#include "portapack_persistent_memory.hpp"
#include <stdint.h>
#include <stddef.h>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cmath>
#include <complex>
#include <limits>
static_assert(CH_DBG_ENABLED,"fail-stop must not compile out");
namespace ui::external_app::neptun_ui_lab {
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "config_wire.hpp"
#include "bt_wire.hpp"
#include "f12_target_bridge.hpp"
#include "f12_native_rx_owner.hpp"
#include "f12_display_view.hpp"
#include "f12_stream_wire.hpp"
#include "f12_native_address.generated.hpp"
static_assert(F12_FIXED_ADDRESS%8u==0u&&F12_FIXED_ADDRESS>=0x10000000u&&
              F12_FIXED_ADDRESS<=0x10020000u-sizeof(neptun::f12::native::Mailbox),"F12 address range");
extern "C" {
extern const uint32_t f12_native_slot_address;
}
enum class LabState { Cold, Live, Error, Stopped, RetiredFault };
// A dirty ancestor forces all child pixels to be restored by native Painter.
static bool ancestor_dirty(const Widget& w){
    for(auto* p=w.parent();p;p=p->parent())if(p->dirty())return true;
    return false;
}
// One app-local construction path; use the native View-style default Widget
// constructor and set the rectangle explicitly, avoiding duplicated SDK ctor bodies.
class LocalWidget : public Widget {
protected:
    __attribute__((noinline)) explicit LocalWidget(Rect r):Widget(){set_parent_rect(r);}
};
// Fixed single-line field: native glyph background replaces only changed cells.
class QuietText final:public LocalWidget {
public:
    QuietText(Rect r,const char* initial,uint32_t period,uint32_t values=0xffffffffu,bool full_line=false):LocalWidget(r),period_{period},values_{values},full_line_{full_line}{
        set(initial);std::memcpy(shown_,wanted_,sizeof(shown_));
    }
    void set(std::string_view value){
        const unsigned n=value.size()<sizeof(wanted_)?unsigned(value.size()):sizeof(wanted_);
        for(unsigned k=0;k<sizeof(wanted_);++k)wanted_[k]=k<n?value[k]:' ';
    }
    void flush(uint32_t now,bool force=false){
        if(std::memcmp(shown_,wanted_,sizeof(shown_))==0)return;
        if(!force&&now-last_<MS2ST(period_))return;
        std::memcpy(shown_,wanted_,sizeof(shown_));last_=now;
        pending_=pending_||!dirty();set_dirty();
    }
    void on_show() override {painted_=false;set_dirty();}
    void paint(Painter& p) override {
        const auto r=screen_rect();
        const auto& st=style();
        const int cw=st.font.char_width(),lh=st.font.line_height();
        const bool full=!painted_||!pending_||ancestor_dirty(*this);
        if(full_line_&&cw>0&&lh>0&&lh<=r.height()){
            unsigned count=unsigned(r.width()/cw);if(count>sizeof(shown_))count=sizeof(shown_);
            p.fill_rectangle(r,st.background);
            const Style line{st.font,st.background,Color::yellow()};
            p.draw_string(Point{Coord(r.left()),Coord(r.top())},line,std::string_view{shown_,count});
            std::memcpy(pixels_,shown_,sizeof(pixels_));painted_=true;pending_=false;return;
        }
        if(full)p.fill_rectangle(r,st.background);
        if(cw>0&&lh>0&&lh<=r.height()){
            unsigned n=unsigned(r.width()/cw);
            if(n>sizeof(shown_))n=sizeof(shown_);
            for(unsigned k=0;k<n;++k){
                if(full||shown_[k]!=pixels_[k]){
                    const auto x=Coord(r.left()+int(k)*cw);
                    const Style cell{st.font,st.background,(values_&(1u<<k))?Color::yellow():Color::cyan()};
                    p.fill_rectangle(Rect{x,Coord(r.top()),Coord(cw),Coord(lh)},st.background);
                    p.draw_string(Point{x,Coord(r.top())},cell,std::string_view{shown_+k,1});
                }
            }
            std::memcpy(pixels_,shown_,sizeof(pixels_));
            painted_=true;
        }else painted_=false;
        pending_=false;
    }
private:
    char wanted_[32]{},shown_[32]{},pixels_[32]{};
    uint32_t period_,last_=0,values_;
    bool full_line_,painted_=false,pending_=false;
};
// Native INDICATOR meter; normal updates touch only changed LED segments.
class BarMeter final:public LocalWidget {
public:
    BarMeter(Rect r,bool activity):LocalWidget(r),activity_{activity}{}
    void present(bool valid,unsigned count,unsigned peak=0){
        if(valid_==valid&&count_==count&&peak_==peak)return;
        valid_=valid;count_=count;peak_=peak;
        pending_=pending_||!dirty();set_dirty();
    }
    void on_show() override {painted_=false;set_dirty();}
    void paint(Painter& p) override {
        const auto r=screen_rect();
        const Color lit=activity_?Color::yellow():Color::green();
        const Color dim=activity_?Color::RGB(0x39331b):Color::RGB(0x193826);
        const bool full=!painted_||!pending_||ancestor_dirty(*this);
        if(full)p.fill_rectangle(r,style().background);
        for(unsigned k=0;k<56;++k){
            const unsigned next=segment(valid_,count_,peak_,k);
            if(full||next!=segment(old_valid_,old_count_,old_peak_,k)){
                const Color c=next==3?Color::red():next==2?lit:next==1?dim:Color::dark_grey();
                p.fill_rectangle(Rect{Coord(r.left()+4+4*k),Coord(r.top()+2),3,6},c);
            }
        }
        old_valid_=valid_;old_count_=count_;old_peak_=peak_;painted_=true;pending_=false;
    }
private:
    static unsigned segment(bool valid,unsigned count,unsigned peak,unsigned k){
        if(!valid)return 0;
        if(k<peak&&peak-k<=2u)return 3;
        return k<count?2u:1u;
    }
    bool activity_,valid_=false,old_valid_=false,painted_=false,pending_=false;
    unsigned count_=0,peak_=0,old_count_=0,old_peak_=0;
};
// INDICATOR visual_peak.hpp: wall-clock visual history, not DSP.
struct VisualPeak {
    uint32_t at=0;unsigned level=0;
    void reset(){level=0;}
    unsigned value(uint32_t now)const{
        const uint32_t age=now-at;
        const uint32_t decay=age>MS2ST(500)?(age-MS2ST(500))/MS2ST(50):0;
        return decay>=level?0u:level-decay;
    }
    void observe(unsigned n,uint32_t now){
        if(n&&n<=56u&&n>=value(now)){level=n;at=now;}
    }
};
// Short, independent visual pulse history. A rise is always from a real ACT result.
struct VisualFlash {
    uint32_t at=0;unsigned level=0;
    void reset(){level=0;}
    unsigned value(uint32_t now)const{
        const uint32_t age=now-at;
        const uint32_t step=MS2ST(3)>0?MS2ST(3):1;
        const uint32_t decay=age>MS2ST(25)?(age-MS2ST(25))/step:0;
        return decay>=level?0u:level-decay;
    }
    void observe(unsigned n,uint32_t now){
        if(n&&n<=56u&&n>=value(now)){level=n;at=now;}
    }
};
// App-owned field patterned on INDICATOR LocalButton, not derived from stock Button.
class EncoderField final:public LocalWidget {
public:
    EncoderField(Rect r,const char* title,int* direction):LocalWidget(r),direction_{direction}{
        set_focusable(true);set_text(title);
    }
    void set_editable(bool enabled){
        editable_=enabled;set_focusable(enabled);if(!enabled)tracking_=false;
    }
    void set_text(const char* title){
        unsigned n=0;while(n<sizeof(label_)-1&&title[n])++n;
        if(n==length_&&std::memcmp(label_,title,n)==0)return;
        std::memcpy(label_,title,n);label_[n]=0;length_=n;set_dirty();
    }
    void paint(Painter& p) override {
        const auto r=screen_rect();
        const bool selected=has_focus();
        const Color bg=selected?Color::yellow():Color::RGB(0x15374d);
        const Color fg=selected?Color::black():Color::yellow();
        p.fill_rectangle(r,bg);
        const Style st{style().font,bg,fg};
        unsigned split=0;while(split<length_&&label_[split]!=' ')++split;
        if(split<length_&&(label_[0]=='L'||label_[0]=='V'||label_[0]=='P'||label_[0]=='M')){
            const Style name{style().font,bg,selected?Color::black():Color::cyan()};
            p.draw_string(Point{Coord(r.left()+4),Coord(r.top()+3)},name,std::string_view{label_,split});
            p.draw_string(Point{Coord(r.left()+4+int(split+1)*style().font.char_width()),Coord(r.top()+3)},st,std::string_view{label_+split+1,length_-split-1});
        }else p.draw_string(Point{Coord(r.left()+4),Coord(r.top()+3)},st,std::string_view{label_,length_});
    }
    bool on_encoder(const EncoderEvent e) override {
        if(!direction_||!editable_)return false;
        const int d=e>32?32:e< -32?-32:int(e);
        const int v=*direction_+d;
        *direction_=v>32?32:v< -32?-32:v;
        return true;
    }
    bool on_touch(const TouchEvent e) override {
        if(!editable_)return false;
        if(e.type==TouchEvent::Type::End){
            const bool was=tracking_;tracking_=false;return was;
        }
        if(e.type==TouchEvent::Type::Start){
            const auto r=screen_rect();
            const int x=e.point.x()-r.left(),y=e.point.y()-r.top();
            if(x<0||y<0||x>=r.width()||y>=r.height())return false;
            focus();tracking_=true;return true;
        }
        return tracking_;
    }
    void on_focus() override {set_dirty();}
    void on_blur() override {tracking_=false;set_dirty();}
    void on_hide() override {tracking_=false;}
private:
    int* direction_;
    char label_[12]{};
    unsigned length_=0;
    bool tracking_=false,editable_=true;
};
// Two aggregate occupancy plots, never a decoded or symbol-aligned constellation.
// One display context at a time. Scanning never merges different centers.
class ModPlot final:public LocalWidget {
public:
    ModPlot():LocalWidget(Rect{4,96,232,96}){}
    void clear(){
        std::memset(density_,0,sizeof(density_));std::memset(shown_,0,sizeof(shown_));
        active_=false;remainder_=0;pending_=true;set_dirty();
    }
    void advance(uint32_t now,uint32_t span,bool frozen){
        if(!active_)return;
        if(frozen){decay_=now;return;}
        const uint32_t elapsed=now-decay_;
        if(elapsed<MS2ST(100))return;
        decay_=now;
        const unsigned loss=neptun_mod::fade_units(elapsed,span,remainder_);
        if(!loss)return;
        for(unsigned a=0;a<2;++a)for(unsigned j=0;j<1024;++j){
            auto& c=density_[a][j];c=uint8_t(c>loss?c-loss:0u);
        }
    }
    bool accumulate(const neptun_mod::View& v,unsigned context,uint32_t now,uint32_t span,bool frozen,unsigned weight){
        if(!v.count||!neptun_mod::context_allowed(active_,context_,context,now-context_at_,span,frozen))return false;
        if(!active_||context!=context_){
            std::memset(density_,0,sizeof(density_));context_=context;context_at_=decay_=now;remainder_=0;active_=true;
        }else advance(now,span,false);
        for(unsigned a=0;a<2;++a){
            const auto* points=a?v.phase:v.iq;
            for(unsigned j=0;j<neptun_mod::slots;++j){
                const unsigned code=points[j];if(!code)break;
                auto& c=density_[a][code&1023u];const unsigned sum=unsigned(c)+weight*(code>>10);
                c=uint8_t(sum>255u?255u:sum);
            }
        }
        return true;
    }
    void present(){
        bool changed=false;
        for(unsigned a=0;a<2;++a)for(unsigned j=0;j<512;++j){
            const uint8_t packed=uint8_t(neptun_mod::phosphor_level(density_[a][2*j])|
                (neptun_mod::phosphor_level(density_[a][2*j+1])<<4));
            if(shown_[a][j]!=packed){shown_[a][j]=packed;changed=true;}
        }
        if(changed){pending_=pending_||!dirty();set_dirty();}
    }
    void on_show() override {painted_=false;set_dirty();}
    void paint(Painter& p) override {
        const auto r=screen_rect();
        const bool full=!painted_||!pending_||ancestor_dirty(*this);
        const auto bg=Color::black(),axis=Color::dark_grey();
        if(full)p.fill_rectangle(r,bg);
        for(unsigned panel=0;panel<2;++panel){
            const int left=r.left()+int(panel)*120+8;
            for(unsigned y=0;y<32;++y)for(unsigned x=0;x<32;++x){
                const unsigned k=y*32u+x,shift=4u*(k%2u);
                const unsigned c=(shown_[panel][k/2u]>>shift)&15u,old=(old_[panel][k/2u]>>shift)&15u;
                if(!full&&c==old)continue;
                const auto px=Coord(left+int(x)*3),py=Coord(r.top()+int(31u-y)*3);
                if(!full)p.fill_rectangle(Rect{px,py,3,3},bg);
                if(x==16u)p.fill_rectangle(Rect{Coord(px+1),py,1,3},axis);
                if(!panel&&y==16u)p.fill_rectangle(Rect{px,Coord(py+1),3,1},axis);
                if(c){
                    const unsigned light=c*31u;
                    const Color dot=Color::RGB(panel?((light<<16)|(c*26u<<8)):(light<<8)|(c*12u));
                    const Coord size=Coord(c>=5u?2:1);
                    p.fill_rectangle(Rect{Coord(px+1),Coord(py+1),size,size},dot);
                }
            }
        }
        std::memcpy(old_,shown_,sizeof(old_));painted_=true;pending_=false;
    }
private:
    uint8_t density_[2][1024]{},shown_[2][512]{},old_[2][512]{};
    unsigned context_=0;
    uint32_t context_at_=0,decay_=0,remainder_=0;
    bool active_=false,painted_=false,pending_=false;
};
// Present only the private snapshot copied and acknowledged by the owner.
class F12ScopePlot final:public LocalWidget {
public:
    F12ScopePlot():LocalWidget(Rect{4,96,232,96}){}
    void present(const neptun::f12::Snapshot* s){
        if(!neptun::f12::display::trace_valid(s)){if(bins_){bins_=0;set_dirty();}return;}
        unsigned low=neptun::f12::max_envelope,high=0;
        for(unsigned k=0;k<s->bins;++k){const auto b=s->trace[k];if(b.lo<low)low=b.lo;if(b.hi>high)high=b.hi;}
        // Relative presentation only, no modification of the measured values.
        const unsigned span=high-low<16u?16u:high-low;
        bool changed=bins_!=s->bins;
        for(unsigned k=0;k<s->bins;++k){
            const auto b=s->trace[k];
            const uint8_t a=uint8_t((unsigned(b.lo)-low)*87u/span),z=uint8_t((unsigned(b.hi)-low)*87u/span);
            changed|=a!=lo_[k]||z!=hi_[k];lo_[k]=a;hi_[k]=z;
        }
        bins_=s->bins;if(changed)set_dirty();
    }
    void on_show() override {set_dirty();}
    void paint(Painter& p) override {
        const auto r=screen_rect();p.fill_rectangle(r,Color::black());
        for(unsigned k=1;k<4;++k)p.fill_rectangle(Rect{Coord(r.left()),Coord(r.top()+k*24),Coord(r.width()),1},Color::dark_grey());
        if(!bins_)return;
        for(unsigned k=0;k<bins_;++k){
            const int x0=int(k)*r.width()/int(bins_),x1=int(k+1u)*r.width()/int(bins_);
            p.fill_rectangle(Rect{Coord(r.left()+x0),Coord(r.top()+91-hi_[k]),Coord(x1-x0),Coord(1+hi_[k]-lo_[k])},Color::green());
        }
    }
private:
    uint8_t lo_[neptun::f12::scope_bins]{},hi_[neptun::f12::scope_bins]{};
    unsigned bins_=0;
};
enum class Identification:uint8_t {Stopped,Missing,Unknown,Match,Recent,Clip};
class IdentificationPanel final:public LocalWidget {
public:
    IdentificationPanel():LocalWidget(Rect{4,256,232,16}){}
    void present(Identification v){
        wanted_=v;
        const auto now=chTimeNow();
        if(v==Identification::Stopped){have_result_=have_warning_=false;}
        else if(v==Identification::Match){result_at_=now;have_result_=true;}
        else if(v==Identification::Clip){warning_at_=now;have_warning_=true;}
    }
    void flush(uint32_t now,uint32_t duration,bool force=false){
        auto next=wanted_;unsigned age=0;
        if(next==Identification::Unknown||next==Identification::Recent){
            if(have_warning_&&neptun_mod::held(now,warning_at_,duration)){
                next=Identification::Clip;age=1u+(now-warning_at_)/MS2ST(1000);
            }else if(have_result_&&neptun_mod::held(now,result_at_,duration)){
                next=Identification::Recent;age=1u+(now-result_at_)/MS2ST(1000);
            }else next=Identification::Unknown;
        }
        if(next==value_&&age==age_)return;
        if(!force&&next!=Identification::Stopped&&next!=Identification::Missing&&
            next!=Identification::Clip&&now-last_<MS2ST(100))return;
        value_=next;age_=age;last_=now;set_dirty();
    }
    void paint(Painter& p) override {
        const auto r=screen_rect();
        const auto bg=Color::RGB(0x102436);
        p.fill_rectangle(r,bg);
        const bool match=value_==Identification::Match||value_==Identification::Recent;
        const Style result{style().font,bg,value_==Identification::Clip?(age_?Color::yellow():Color::red()):match?Color::yellow():Color::white()};
        const char* word="RF OFF";
        if(value_==Identification::Missing)word="NO VALID DATA";
        else if(value_==Identification::Unknown)word="TYPE UNCONFIRMED";
        else if(value_==Identification::Match)word="SYNC CANDIDATE";
        else if(value_==Identification::Clip&&!age_)word="RAIL / INVALID BLOCK";
        else if(age_){
            char line[]="SYNC HOLD 00s";
            if(value_==Identification::Clip){line[0]='R';line[1]='A';line[2]='I';line[3]='L';}
            const unsigned age=age_-1u;
            line[10]=char('0'+age/10u%10u);line[11]=char('0'+age%10u);
            p.draw_string(Point{Coord(r.left()+4),Coord(r.top())},result,std::string_view{line,sizeof(line)-1});return;
        }
        p.draw_string(Point{Coord(r.left()+4),Coord(r.top())},result,std::string_view{word});
    }
private:
    Identification value_=Identification::Stopped,wanted_=Identification::Stopped;
    uint32_t last_=0,result_at_=0,warning_at_=0;
    unsigned age_=0;
    bool have_result_=false,have_warning_=false;
};
static const uint32_t phosphor_ms[8] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.f11_times"),used))={500,1000,3000,5000,10000,30000,0,10000};
static const uint32_t message_ms[6] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.f11_times"),used))={1000,2000,3000,5000,10000,15000};
// ChibiOS system ticks: 1 ms resolution, unsigned modular subtraction.
static_assert(CH_FREQUENCY==1000,"PERF UI tick frequency");
static_assert(sizeof(systime_t)==4&&!std::numeric_limits<systime_t>::is_signed,"PERF UI tick width");
struct UiPerf {
    uint32_t last=0,max=0;
    void observe(uint32_t begin,uint32_t end){
        last=uint32_t(end-begin);
        if(last>max)max=last;
    }
    void format(char (&line)[27])const{
        uint32_t a=last,b=max;
        for(int k=12;k>=3;--k){
            line[k]=char('0'+a%10u);a/=10u;
            line[k+11]=char('0'+b%10u);b/=10u;
        }
    }
};
struct PerfMeter {
    UiPerf value{};
    bool valid=false;
    void observe(uint32_t begin,uint32_t end){value.observe(begin,end);valid=true;}
    void ticks(uint32_t elapsed){observe(0,elapsed);}
    void format(char (&line)[27])const{
        if(valid){value.format(line);return;}
        for(unsigned k=3;k<=12;++k){line[k]='-';line[k+11]='-';}
    }
};
class M4LabView final : public View {
public:
    explicit M4LabView(NavigationView& nav);
    M4LabView(const M4LabView&)=delete;
    M4LabView& operator=(const M4LabView&)=delete;
    ~M4LabView() override {shutdown_owned();}
    std::string title() const override {return "n-BT";}
    void focus() override {start_button.focus();}
private:
    bool fpga_rate_=false;
    // Explicit, temporary laboratory stream; never silently persist the mode.
    bool stream_requested_=false,stream_active_=false,audio_lease_=false;
    ::audio::Rate prior_audio_rate_=::audio::Rate::Hz_48000;
    neptun::f12::stream_wire::Report stream_report_{};
    uint8_t stream_fault_flags_=0,stream_stop_stage_=0;
    uint32_t stream_data_at_=0;
    uint32_t live_fs()const{return fpga_rate_?4000000u:20000000u;}
    LabState state_{LabState::Cold};
    bool owned_=false,live_running_=false,live_quiet_=false,rx_enabled_=false;
    bool settling_=false,setup_=false,capture_pending_=false;
    uint32_t capture_requested_at_=0;
    uint32_t live_request_=0,last_=0,last_hit_=0,rf_tick_=0,display_tick_=0;
    // Address generated from exact linked M4 ELF. No wire-supplied pointer.
    neptun::f12::target::DisplaySide f12_display_{*reinterpret_cast<volatile neptun::f12::native::Mailbox*>(uintptr_t(*static_cast<const volatile uint32_t*>(&f12_native_slot_address)))};
    unsigned index_=0,mode_=0,observed_=0,peak_=0,captures_=0;
    bool has_hit_=false,rf_valid_=false;
    uint16_t rf_hold_=0;
    uint32_t avg_display_=0,act_display_=0;
    VisualPeak avg_peak_{},act_peak_{};
    VisualFlash act_flash_{};
    rf::Frequency saved_center_{0};
    uint32_t saved_rate_{0},saved_bandwidth_{0};
    ReceiverModel::Mode saved_mode_{ReceiverModel::Mode::SpectrumAnalysis};
    uint8_t saved_lna_{0},saved_vga_{0},lna_=24,vga_=20;
    bool saved_amp_{false};
    int mode_delta_=0,lna_delta_=0,vga_delta_=0,rate_delta_=0;
    int ph_delta_=0,msg_delta_=0,hold_delta_=0,scale_delta_=0;
    unsigned ph_index_=3,msg_index_=3,plot_context_=0,plot_zoom_=0,scale_mode_=1,settings_page_=0;
    uint32_t settings_generation_=0;unsigned settings_slot_=0,rail_pairs_=0,rail_total_=0;
    uint32_t valid_blocks_=0,invalid_blocks_=0,gap_blocks_=0,plot_sample_at_=0,quality_at_=0;
    bool plot_hold_=false,plot_mixed_=false,plot_live_=false;
    PerfMeter ui_perf_{},tx_perf_{},rx_perf_{},dsp_perf_{},retune_perf_{},settle_perf_{},sweep_perf_{},frame_perf_{};
    uint32_t sweep_at_=0,frame_at_=0;
    bool frame_seen_=false;
    uint32_t phosphor_ticks()const{return MS2ST(phosphor_ms[ph_index_]);}
    uint32_t message_ticks()const{return MS2ST(message_ms[msg_index_]);}
    QuietText frame_line{{4,192,232,16},"RX 000000 / SYNC 000000",250u,0x7e01f8u};
    QuietText frequency{{4,0,232,16},"AUTO / ALL 40 CENTERS",100u,0xfffffff8u};
    QuietText status{{4,16,232,16},"RF OFF",100u,0xffffffffu,true};
    QuietText level{{4,32,232,16},"DC / NO DATA",125u,0xfffffff0u};
    BarMeter meter{{4,48,232,8},false};
    QuietText act_level{{4,56,232,16},"AC / NO DATA",125u,0xfffffff0u};
    BarMeter act_meter{{4,72,232,8},true};
    QuietText mod_title{{4,80,232,16},"IQ / PH",100u,0xffffe000u};
    ModPlot mod_plot{};
    QuietText time_titles{{4,192,232,16},"ENVELOPE / AUTO SCALE",0u,0u};
    QuietText time_values{{4,208,232,16},"WAITING FOR VALID DATA",100u};
    F12ScopePlot scope_plot{};
    uint32_t displayed_timing_seq_=0;
    QuietText sync_stats{{4,224,232,16},"SYNC -- / PK --",125u};
    QuietText mod_stats{{4,208,232,16},"CV2 -- K -- R2 --",100u,0x7878f0u};
    IdentificationPanel identification{};
    uint32_t last_mod_=0;
    bool mod_valid_=false;
    QuietText rf_peak_text{{4,224,232,16},"RF PK --",125u,0xffffffc0u};
    EncoderField mode_field{{4,96,112,24},"AUTO40",&mode_delta_};
    EncoderField lna_field{{4,124,112,24},"LNA 24",&lna_delta_};
    EncoderField vga_field{{124,124,112,24},"VGA 20",&vga_delta_};
    Button start_button{{4,278,72,26},"START"};
    Button stop_button{{4,278,72,26},"STOP"};
    EncoderField rate_field{{124,96,112,24},"20M",&rate_delta_};
    Button settings_button{{146,278,42,26},"SET"};
    Button exit_button{{190,278,46,26},"EXIT"};
    EncoderField ph_field{{4,152,112,24},"PH 5s",&ph_delta_};
    EncoderField msg_field{{124,152,112,24},"MSG 5s",&msg_delta_};
    EncoderField hold_field{{4,180,112,24},"LIVE",&hold_delta_};
    Button clear_button{{78,278,66,26},"DETAIL"};
    Button clear_plot_button{{4,256,80,22},"CLEAR"};
    QuietText quality_line{{4,240,232,16},"V 000000 X 000000 G 000000",250u,0x3f9fcfcu};
    QuietText rail_line{{4,240,232,16},"RAIL -- / NO DATA",250u};
    EncoderField scale_field{{124,180,112,24},"SCALE AUTO",&scale_delta_};
    QuietText perf_line{{4,256,232,22},"UI 0000000000/0000000000ms",250u};
    MessageHandlerRegistration frame_handler{Message::ID::DisplayFrameSync,[this](const Message* const){sample();}};
    neptun::f12::rx_owner::NativeOwner f12_owner_{};
    neptun::f12::rx_owner::LegacyProof f12_proof() const {
        return {owned_,live_quiet_,shared_memory.baseband_ready&&
            shared_memory.baseband_message==nullptr&&!shared_memory.m4_panic_msg[0]};
    }
    bool channel_empty() const {return neptun_spectrum::empty(shared_memory.bb_data.data);}
    const char* live_block_reason() const;
    bool acquire_stream_audio();
    bool release_stream_audio();
    bool stop_stream();
    void sample_stream();
    volatile neptun::f12::native::Mailbox& stream_slot()const{return *reinterpret_cast<volatile neptun::f12::native::Mailbox*>(uintptr_t(*static_cast<const volatile uint32_t*>(&f12_native_slot_address)));}
    void start();
    void stop();
    void sample();
    bool arm_capture();
    bool collect_capture(neptun_rx_result::Status& result,neptun_bt_wire::Result& m,neptun_mod::View& mv);
    bool drain_capture();
    void shutdown_owned();
    void disable_live_radio();
    void live_fault();
    void stream_panic();
    void sync_run_button();
    void setup_refresh();
    void apply_encoder();
    void graphics_refresh();
    void next_settings();
    void graphics_action();
    void load_settings();
    bool save_settings();
    void render_rail();
    void render_perf();
    void apply_graphics();
    void render_quality();
    void render_plot_title(uint32_t now);
    void tune();
    void render_counts();
    void service_ui(bool force=false);
    void clear_mod(){
        mod_valid_=false;plot_live_=false;mod_plot.clear();
        if(settings_page_==2u)mod_title.set(stream_requested_?"IQ/PH NOT IN STREAM":"IQ / PH / NO DATA");
        mod_stats.set("CV2 -- K -- R2 --");
        const auto now=chTimeNow();mod_title.flush(now,true);mod_stats.flush(now,true);
    }
    void show_mod(const neptun_mod::View& v,bool clipped,uint32_t requested_at){
        if(!v.count)return;
        mod_valid_=true;plot_sample_at_=requested_at;plot_context_=index_;plot_zoom_=v.zoom;plot_mixed_=clipped;plot_live_=!clipped;
        char stats[]="CV2 0.00 K 0.00 R2 0.00";
        const unsigned vals[3]={v.cv2,v.kurt,v.r1sq};
        for(unsigned j=0;j<3;++j){
            const unsigned pos=j==0?4:j==1?11:19,z=vals[j];
            stats[pos]=char('0'+z/100u);stats[pos+2]=char('0'+z/10u%10u);stats[pos+3]=char('0'+z%10u);
        }
        mod_stats.set(std::string_view{stats,sizeof(stats)-1});
    }
    int64_t center() const {
        return int64_t(2402000000u+index_*2000000u);
    }
    void clear_rf(bool clear_graph=true){
        f12_display_.invalidate();if(!capture_pending_)f12_owner_.invalidate();
        stream_report_.sequence=0;stream_report_.feature.scope.count=0;
        rf_valid_=false;rf_hold_=0;avg_display_=0;act_display_=0;
        avg_peak_.reset();act_peak_.reset();act_flash_.reset();
        level.set("DC / NO DATA");
        act_level.set("AC / NO DATA");meter.present(false,0);act_meter.present(false,0);
        rf_peak_text.set("RF PK --");sync_stats.set("SYNC -- / PK --");if(clear_graph)clear_mod();
    }
    static unsigned power_loss_q8(uint32_t p){
        // Same 128^2 reference as INDICATOR; 3 dB/octave display only.
        if(!p)return 99;
        unsigned loss=0;
        while(p<4194304u&&loss<90u){p<<=1;loss+=3u;}
        return loss;
    }
    static unsigned power_loss(uint32_t p){return power_loss_q8(p*256u);}
    static unsigned bar_segments(unsigned loss){
        return loss>=60u?0u:((60u-loss)*56u+30u)/60u;
    }
    // Display-only rational one-pole response. No interpolation of missing RF.
    static uint32_t follow_display(uint32_t old,uint32_t target,uint32_t dt,uint32_t tau){
        if(!dt)return old;
        const uint32_t alpha=(dt*256u)/(tau+dt);
        const uint32_t diff=target>=old?target-old:old-target;
        const uint32_t step=(diff*alpha+128u)/256u;
        return target>=old?old+step:old-step;
    }
    void render_rf(uint32_t avg,uint32_t act,uint16_t p){
        const auto now=chTimeNow();
        if(!rf_valid_||now-rf_tick_>=MS2ST(2000)||p>rf_hold_){
            rf_hold_=p;rf_tick_=now;
        }
        if(!rf_valid_){avg_display_=avg;act_display_=act;}
        else{
            uint32_t dt=now-display_tick_;
            if(dt>MS2ST(100))dt=MS2ST(100);
            avg_display_=follow_display(avg_display_,avg,dt,avg>=avg_display_?MS2ST(150):MS2ST(400));
            act_display_=act;
        }
        display_tick_=now;rf_valid_=true;
        const unsigned al=power_loss_q8(avg_display_),xl=power_loss_q8(act_display_);
        const unsigned pl=power_loss(rf_hold_);
        char av[]="DC  ~-00 dBFS";
        av[6]=char('0'+al/10u);av[7]=char('0'+al%10u);
        level.set(std::string_view{av,sizeof(av)-1});
        char ac[]="AC  ~-00 dBFS";
        ac[6]=char('0'+xl/10u);ac[7]=char('0'+xl%10u);
        act_level.set(std::string_view{ac,sizeof(ac)-1});
        avg_peak_.observe(bar_segments(power_loss_q8(avg)),now);
        act_peak_.observe(bar_segments(xl),now);
        act_flash_.observe(bar_segments(xl),now);
        char pk[]="RF PK ~-00 dBFS HOLD";
        pk[8]=char('0'+pl/10u);pk[9]=char('0'+pl%10u);
        rf_peak_text.set(std::string_view{pk,sizeof(pk)-1});
    }
    static unsigned db_loss(uint32_t sum,uint32_t hits){
        if(!hits||!sum)return 99;
        return power_loss(sum/(160u*hits));
    }
    void render_level(unsigned loss){
        char value[]="SYNC -00 / PK -00 dBFS";
        value[6]=char('0'+loss/10u);value[7]=char('0'+loss%10u);
        value[15]=char('0'+peak_/10u);value[16]=char('0'+peak_%10u);
        sync_stats.set(std::string_view{value,sizeof(value)-1});status.set("SIGNAL PRESENT");
    }
};
M4LabView::M4LabView(NavigationView& nav){
    add_children({&frame_line,&frequency,&status,&level,&meter,&act_level,&act_meter,&mod_title,&mod_plot,&mod_stats,&identification,&rf_peak_text,
                  &time_titles,&time_values,&scope_plot,&sync_stats,&mode_field,&lna_field,&vga_field,&start_button,&stop_button,&rate_field,&settings_button,&exit_button,
                  &ph_field,&msg_field,&hold_field,&clear_button,&quality_line,&rail_line,&scale_field,&perf_line,&clear_plot_button});
    start_button.on_select=[this](Button&){start();};
    stop_button.on_select=[this](Button&){stop();};
    exit_button.on_select=[this,&nav](Button&){if(state_!=LabState::Error)nav.pop();};
    settings_button.on_select=[this](Button&){next_settings();};
    clear_button.on_select=[this](Button&){graphics_action();};
    clear_plot_button.on_select=[this](Button&){clear_mod();set_dirty();};
    load_settings();sync_run_button();setup_refresh();graphics_refresh();service_ui(true);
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
void M4LabView::sync_run_button(){
    start_button.hidden(live_running_||state_==LabState::RetiredFault);
    stop_button.hidden(!live_running_);
    mode_field.set_editable(!live_running_);
    lna_field.set_editable(!live_running_);
    vga_field.set_editable(!live_running_);
    rate_field.set_editable(!live_running_);
    if(settings_page_==1u)quality_line.set(live_running_?"STOP TO EDIT RF / SAVE":"EDIT / ENCODER / SAVE");
    set_dirty();
}
void M4LabView::next_settings(){
    settings_page_=settings_page_==1u?0u:1u;
    graphics_refresh();set_dirty();settings_button.focus();service_ui(true);
}
void M4LabView::graphics_action(){
    if(settings_page_==1u){
        if(live_running_)status.set("STOP BEFORE SAVE");
        else {apply_encoder();apply_graphics();status.set(save_settings()?"SET SAVED":"SET SD ERROR");}
    }else{
        settings_page_=settings_page_==0u?2u:settings_page_==7u?0u:settings_page_+1u;
        graphics_refresh();set_dirty();clear_button.focus();
    }
    service_ui(true);
}
void M4LabView::graphics_refresh(){
    const bool normal=settings_page_==0u,setup=settings_page_==1u,detail=settings_page_>=2u;
    const bool iq=settings_page_==2u,quality=settings_page_==7u,perf=settings_page_>=3u&&!quality;
    mode_field.hidden(!setup);lna_field.hidden(!setup);vga_field.hidden(!setup);rate_field.hidden(!setup);
    ph_field.hidden(!setup);msg_field.hidden(!setup);hold_field.hidden(!setup);scale_field.hidden(!setup);
    frame_line.hidden(!detail);mod_stats.hidden(!iq);identification.hidden(!normal);
    mod_plot.hidden(!iq);scope_plot.hidden(!normal);time_titles.hidden(!normal);time_values.hidden(!normal);
    rf_peak_text.hidden(!detail||quality);sync_stats.hidden(!quality);
    quality_line.hidden(!(setup||iq));rail_line.hidden(!(quality||perf));perf_line.hidden(!perf);
    clear_plot_button.hidden(!iq);
    settings_button.set_text(setup?"HOME":"SET");
    clear_button.set_text(setup?"SAVE":normal?"DETAIL":settings_page_==7u?"HOME":"NEXT");
    if(normal){
        mod_title.set("ENVELOPE / AUTO SCALE");displayed_timing_seq_=0;scope_plot.present(nullptr);
        time_values.set("WAITING FOR VALID DATA");
    }else if(setup){
        mod_title.set("SETTINGS / TURN ENCODER");
        quality_line.set(live_running_?"STOP TO EDIT RF / SAVE":"EDIT / ENCODER / SAVE");
    }else if(quality)mod_title.set("MEASUREMENT QUALITY");
    else if(perf)mod_title.set(stream_requested_&&settings_page_==4u?"RX / DSP MAX MS":"PERFORMANCE / MS");
    else if(mod_valid_)render_plot_title(chTimeNow());
    else mod_title.set(stream_requested_?"IQ/PH NOT IN STREAM":"IQ / PH / NO DATA");
    mod_title.flush(chTimeNow(),true);
    char ph[]="PH 00s",msg[]="MSG 00s";
    const unsigned p=phosphor_ms[ph_index_]/1000u,m=message_ms[msg_index_]/1000u;
    ph[3]=char('0'+p/10u);ph[4]=char('0'+p%10u);msg[4]=char('0'+m/10u);msg[5]=char('0'+m%10u);
    ph_field.set_text(ph_index_==7u?"PH ENG":ph_index_==6u?"PH INF":ph_index_==0u?"PH 0.5":ph);
    msg_field.set_text(msg);hold_field.set_text(plot_hold_?"HOLD":"LIVE");
    scale_field.set_text(scale_mode_==0?"SCALE X1":scale_mode_==1?"SCALE AUTO":scale_mode_==2?"SCALE X2":scale_mode_==3?"SCALE X4":"SCALE X8");
    if(iq)render_quality();
    if(quality)render_rail();
    if(setup||iq)quality_line.flush(chTimeNow(),true);
    if(perf){render_perf();const auto now=chTimeNow();rail_line.flush(now,true);perf_line.flush(now,true);}
    if(quality)rail_line.flush(chTimeNow(),true);
}
void M4LabView::apply_graphics(){
    if(!ph_delta_&&!msg_delta_&&!hold_delta_&&!scale_delta_)return;
    if(ph_delta_){const int v=(int(ph_index_)+ph_delta_)%8;ph_index_=unsigned(v<0?v+8:v);clear_mod();}
    if(msg_delta_){const int v=(int(msg_index_)+msg_delta_)%6;msg_index_=unsigned(v<0?v+6:v);}
    if(scale_delta_){const int v=(int(scale_mode_)+scale_delta_)%5;scale_mode_=unsigned(v<0?v+5:v);clear_mod();}
    if(hold_delta_%2){plot_hold_=!plot_hold_;plot_live_=false;mod_plot.advance(chTimeNow(),phosphor_ticks(),true);}
    ph_delta_=msg_delta_=hold_delta_=scale_delta_=0;graphics_refresh();
}
void M4LabView::render_perf(){
    // All rows are LAST/MAX elapsed ms; UI excludes Painter/LCD.
    // TX includes the complete M0 transaction (including pending dwell); RX and DP are measured on M4.
    const PerfMeter* a=&ui_perf_,*b=&tx_perf_;
    const char* labels="UITX";
    if(settings_page_==4u){a=&rx_perf_;b=&dsp_perf_;labels="RXDP";}
    else if(settings_page_==5u){a=&retune_perf_;b=&settle_perf_;labels="RTST";}
    else if(settings_page_==6u){a=&sweep_perf_;b=&frame_perf_;labels="SWFR";}
    char line[]="UI 0000000000/0000000000ms";
    line[0]=labels[0];line[1]=labels[1];a->format(line);
    rail_line.set(std::string_view{line,sizeof(line)-1});
    line[0]=labels[2];line[1]=labels[3];b->format(line);
    perf_line.set(std::string_view{line,sizeof(line)-1});
}
void M4LabView::render_rail(){
    if(stream_requested_){char line[]="PCM MISS 0000000000";uint32_t n=stream_report_.underruns;for(int k=18;k>=9;--k){line[k]=char('0'+n%10u);n/=10u;}rail_line.set(std::string_view{line,sizeof(line)-1});return;}
    if(!rail_total_){rail_line.set("RAIL -- / NO DATA");return;}
    char line[]="RAIL 00000/00000 000.00%";
    unsigned r=rail_pairs_,t=rail_total_,pct=neptun_mod::rail_percent100(r,t);
    for(unsigned k=0;k<5;++k){line[9-k]=char('0'+r%10u);r/=10u;line[15-k]=char('0'+t%10u);t/=10u;}
    line[22]=char('0'+pct%10u);pct/=10u;line[21]=char('0'+pct%10u);pct/=10u;
    line[19]=char('0'+pct%10u);pct/=10u;line[18]=char('0'+pct%10u);pct/=10u;line[17]=char('0'+pct%10u);
    rail_line.set(std::string_view{line,sizeof(line)-1});
}
static const char16_t* settings_path(unsigned slot){return slot?u"/NEPTUN/NBL11B.CFG":u"/NEPTUN/NBL11A.CFG";}
static unsigned read_settings_record(unsigned slot,uint8_t* bytes){
    FIL file{};const auto open=f_open(&file,reinterpret_cast<const TCHAR*>(settings_path(slot)),FA_READ);
    if(open!=FR_OK)return open==FR_NO_FILE||open==FR_NO_PATH?0u:2u;
    UINT got=0;const bool ok=f_size(&file)==neptun_mod::settings_bytes&&
        f_read(&file,bytes,neptun_mod::settings_bytes,&got)==FR_OK&&got==neptun_mod::settings_bytes;
    const auto closed=f_close(&file);return ok&&closed==FR_OK?1u:2u;
}
void M4LabView::load_settings(){
    bool bad=false;
    for(unsigned slot=0;slot<2;++slot){
        uint8_t bytes[neptun_mod::settings_bytes];neptun_mod::Settings s;uint32_t gen=0;
        const unsigned read=read_settings_record(slot,bytes);if(!read)continue;
        if(read!=1||!neptun_mod::decode_settings(bytes,gen,s)){bad=true;continue;}
        if(!settings_generation_||neptun_mod::newer_settings(gen,settings_generation_)){
            settings_generation_=gen;settings_slot_=slot;
            mode_=s.mode;lna_=s.lna;vga_=s.vga;fpga_rate_=s.rate!=0;ph_index_=s.ph;msg_index_=s.msg;scale_mode_=s.scale;
        }
    }
    if(bad)status.set(settings_generation_?"SET RECOVERED / RF OFF":"SET DEFAULT / SD ERROR");
}
bool M4LabView::save_settings(){
    if(live_running_||rx_enabled_||(state_==LabState::Error||state_==LabState::RetiredFault)||(owned_&&!live_quiet_))return false;
    uint8_t bytes[neptun_mod::settings_bytes],check[neptun_mod::settings_bytes];
    const neptun_mod::Settings s{uint8_t(mode_),lna_,vga_,uint8_t(fpga_rate_),uint8_t(ph_index_),uint8_t(msg_index_),uint8_t(scale_mode_)};
    if(settings_generation_&&read_settings_record(settings_slot_,check)==1&&
        neptun_mod::encode_settings(bytes,settings_generation_,s)&&std::memcmp(bytes,check,sizeof(bytes))==0)return true;
    const unsigned slot=settings_slot_^1u;uint32_t gen=settings_generation_+1u;if(!gen)gen=1;
    if(!neptun_mod::encode_settings(bytes,gen,s))return false;
    const auto dir=f_mkdir(reinterpret_cast<const TCHAR*>(u"/NEPTUN"));if(dir!=FR_OK&&dir!=FR_EXIST)return false;
    FIL file{};if(f_open(&file,reinterpret_cast<const TCHAR*>(settings_path(slot)),FA_WRITE|FA_CREATE_ALWAYS)!=FR_OK)return false;
    UINT written=0;const bool ok=f_write(&file,bytes,sizeof(bytes),&written)==FR_OK&&written==sizeof(bytes);
    const auto synced=f_sync(&file),closed=f_close(&file);
    if(!ok||synced!=FR_OK||closed!=FR_OK||read_settings_record(slot,check)!=1||std::memcmp(bytes,check,sizeof(bytes))!=0)return false;
    settings_generation_=gen;settings_slot_=slot;return true;
}
void M4LabView::render_quality(){
    char line[]="V 000000 X 000000 G 000000";
    const uint32_t vals[3]={valid_blocks_,invalid_blocks_,gap_blocks_};
    for(unsigned j=0;j<3;++j){unsigned v=vals[j];for(unsigned k=0;k<6;++k){line[7+9*j-k]=char('0'+v%10u);v/=10u;}}
    quality_line.set(std::string_view{line,sizeof(line)-1});
}
void M4LabView::render_plot_title(uint32_t now){
    if(settings_page_!=2u)return;
    if(!mod_valid_)return;
    char title[]="IQ/PH TOP22 @0000 A00s OK X1";
    unsigned mhz=2402u+plot_context_*2u;
    for(int k=16;k>=13;--k){title[k]=char('0'+mhz%10u);mhz/=10u;}
    unsigned age=(now-plot_sample_at_)/MS2ST(1000);if(age>99u)age=99u;
    title[18]=plot_hold_?'H':'A';title[19]=char('0'+age/10u);title[20]=char('0'+age%10u);
    if(plot_mixed_){title[23]='V';title[24]='*';}
    else if(!plot_live_||plot_hold_||plot_context_!=index_||now-plot_sample_at_>=MS2ST(500)){title[23]='O';title[24]='L';}
    title[27]=char('0'+(1u<<plot_zoom_));
    mod_title.set(std::string_view{title,sizeof(title)-1});
}
void M4LabView::setup_refresh(){
    if(!mode_){frequency.set("AUTO / ALL 40 CENTERS");mode_field.set_text("AUTO40");}
    else if(mode_==1){frequency.set("AUTO / ADV 37 38 39");mode_field.set_text("ADV3");}
    else if(mode_==2){frequency.set("CH 37 / 2402 MHz");mode_field.set_text("CH37");}
    else if(mode_==3){frequency.set("CH 38 / 2426 MHz");mode_field.set_text("CH38");}
    else{frequency.set("CH 39 / 2480 MHz");mode_field.set_text("CH39");}
    char g[]="LNA 00 / VGA 00";
    g[4]=char('0'+lna_/10u);g[5]=char('0'+lna_%10u);
    g[13]=char('0'+vga_/10u);g[14]=char('0'+vga_%10u);
    char l[]="LNA 00";char v[]="VGA 00";
    l[4]=g[4];l[5]=g[5];v[4]=g[13];v[5]=g[14];
    lna_field.set_text(l);vga_field.set_text(v);
    rate_field.set_text(stream_requested_?"4M CONT":fpga_rate_?"4M FPGA":"20M");

}
void M4LabView::apply_encoder(){
    if(live_running_||state_==LabState::Error||state_==LabState::RetiredFault){mode_delta_=lna_delta_=vga_delta_=rate_delta_=0;return;}
    if(!mode_delta_&&!lna_delta_&&!vga_delta_&&!rate_delta_)return;
    if(rate_delta_){const int v=(int(stream_requested_?2:fpga_rate_?1:0)+rate_delta_)%3;const unsigned rate=unsigned(v<0?v+3:v);fpga_rate_=rate!=0;stream_requested_=rate==2;}
    const int m=(int(mode_)+mode_delta_)%5;mode_=unsigned(m<0?m+5:m);
    const int l=int(lna_)+8*lna_delta_,v=int(vga_)+2*vga_delta_;
    lna_=uint8_t(l<0?0:l>40?40:l);vga_=uint8_t(v<0?0:v>62?62:v);
    mode_delta_=lna_delta_=vga_delta_=rate_delta_=0;
    setup_refresh();
}
void M4LabView::tune(){
    if(capture_pending_){live_fault();return;}
    clear_rf(false);
    auto& rx=portapack::receiver_model;
    const auto tune_at=chTimeNow();
    rx.set_target_frequency(center());
    if(rx.target_frequency()!=center()||rx.sampling_rate()!=live_fs()){live_fault();return;}
    retune_perf_.observe(tune_at,chTimeNow());
    char freq[]="RF 0000 MHz / SCAN ";
    if(mode_>=2u)std::memcpy(freq+14,"FIXED",5);
    unsigned mhz=2402u+index_*2u;
    for(int k=6;k>=3;--k){freq[k]=char('0'+mhz%10u);mhz/=10u;}
    frequency.set(std::string_view{freq,sizeof(freq)-1});
    last_=chTimeNow();settling_=true;
}
void M4LabView::start(){
    if(live_running_||state_==LabState::Error||state_==LabState::RetiredFault)return;
    apply_encoder();
    if(stream_requested_&&mode_<2){status.set("CONT: FIXED LAB INPUT");service_ui(true);return;}
    if(const auto* why=live_block_reason()){status.set(why);service_ui(true);return;}
    auto& rx=portapack::receiver_model;
    saved_rate_=rx.sampling_rate();saved_bandwidth_=rx.baseband_bandwidth();
    saved_mode_=rx.modulation();saved_lna_=rx.lna();saved_vga_=rx.vga();
    saved_amp_=rx.rf_amp();saved_center_=rx.target_frequency();
    index_=mode_==3?12u:mode_==4?39u:0u;
    rx.set_target_frequency(center());
    if(rx.target_frequency()!=center()){rx.set_target_frequency(saved_center_);status.set("RX TUNE ERROR");service_ui(true);return;}
    if(!owned_){
        baseband::run_image(portapack::spi_flash::image_tag_t{'N','M','E','2'});
        owned_=true;live_quiet_=true;
        if(!f12_owner_.open(f12_proof())){live_fault();return;}
    }
    if(stream_requested_&&!acquire_stream_audio()){rx.set_target_frequency(saved_center_);status.set("AUDIO LEASE BLOCKED");service_ui(true);return;}
    rx.set_modulation(ReceiverModel::Mode::SpectrumAnalysis);
    rx.set_sampling_rate(live_fs());rx.set_baseband_bandwidth(12000000u);
    rx.set_rf_amp(false);rx.set_lna(lna_);rx.set_vga(vga_);rx.set_hidden_offset(0);
    if(!stream_requested_&&!f12_owner_.resume(f12_proof())){live_fault();return;}
    rx.enable();rx_enabled_=true;live_running_=true;state_=LabState::Live;
    has_hit_=false;peak_=99;observed_=0;captures_=0;valid_blocks_=invalid_blocks_=gap_blocks_=0;rail_pairs_=rail_total_=0;plot_hold_=false;render_counts();render_quality();graphics_refresh();
    clear_rf();identification.present(Identification::Missing);
    status.set(stream_requested_?"LAB ENERGY / PCM":"RX / CHANNEL ENERGY");
    tx_perf_={};rx_perf_={};dsp_perf_={};retune_perf_={};settle_perf_={};sweep_perf_={};frame_perf_={};frame_seen_=false;
    tune();sweep_at_=last_;sync_run_button();stop_button.focus();service_ui(true);
}
void M4LabView::disable_live_radio(){
    live_running_=false;settling_=false;sync_run_button();
    if(!rx_enabled_)return;
    auto& rx=portapack::receiver_model;
    rx.disable();rx_enabled_=false;
    rx.set_target_frequency(saved_center_);
    rx.set_modulation(saved_mode_);rx.set_sampling_rate(saved_rate_);
    rx.set_baseband_bandwidth(saved_bandwidth_);rx.set_rf_amp(saved_amp_);
    rx.set_lna(saved_lna_);rx.set_vga(saved_vga_);
}
void M4LabView::stream_panic(){
    // Diagnostic only. Never substitute a fault record for a quiet proof.
    using namespace neptun::f12::stream_wire;
    if(stream_fault_flags_&RxRetire){chDbgPanic("STREAM RX RETIRE");return;}
    if(stream_fault_flags_&AudioRetire){chDbgPanic("STREAM TX RETIRE");return;}
    if(stream_fault_flags_&RxStart){chDbgPanic("STREAM RX START");return;}
    if(stream_fault_flags_&AudioStart){chDbgPanic("STREAM TX START");return;}
    if(stream_fault_flags_&CoreStart){chDbgPanic("STREAM CORE START");return;}
    if(stream_fault_flags_&RxService){chDbgPanic("STREAM RX SERVICE");return;}
    if(stream_fault_flags_&AudioService){chDbgPanic("STREAM TX SERVICE");return;}
    if(stream_fault_flags_&CoreService){chDbgPanic("STREAM CORE FAULT");return;}
    if(!stream_active_&&audio_lease_){chDbgPanic("STREAM AUDIO RESTORE");return;}
    if(stream_stop_stage_==1u){chDbgPanic("STREAM STOP PRECHECK");return;}
    if(stream_stop_stage_==2u){chDbgPanic("STREAM STOP RECORD");return;}
    if(stream_stop_stage_==3u){chDbgPanic("STREAM STOP STATE");return;}
    if(stream_stop_stage_==4u){chDbgPanic("STREAM STOP RESULT");return;}
    chDbgPanic("STREAM STOP PROOF");
}
void M4LabView::live_fault(){
    const bool stream_failure=stream_active_;
    // Mute without stopping the clock while native TX retirement is unknown.
    if(audio_lease_)::audio::output::mute();
    if(stream_active_&&owned_&&shared_memory.baseband_ready&&
       !shared_memory.baseband_message&&!shared_memory.m4_panic_msg[0])stop_stream();
    if(!stream_active_&&audio_lease_&&live_quiet_)release_stream_audio();
    if(stream_active_||audio_lease_){stream_panic();return;}
    if(stream_failure&&owned_&&live_quiet_&&f12_owner_.pause(f12_proof())){
        // The positive STOP result and audio restoration permit normal
        // image teardown, not restart. Any missing proof still panics.
        disable_live_radio();state_=LabState::RetiredFault;sync_run_button();
        clear_rf();identification.present(Identification::Missing);
        status.set("STREAM FAULT / EXIT");exit_button.focus();service_ui(true);return;
    }
    // Do not change the source clocks under an unretired DMA operation.
    if(capture_pending_&&owned_&&shared_memory.baseband_ready&&
       !shared_memory.baseband_message&&!shared_memory.m4_panic_msg[0])drain_capture();
    f12_owner_.fault();
    if(owned_&&!live_quiet_){chDbgPanic("NEPTUN RX OWNERSHIP");return;}
    disable_live_radio();live_quiet_=false;state_=LabState::Error;
    clear_rf();identification.present(Identification::Missing);status.set("RX FAULT / POWER OFF");service_ui(true);
    chDbgPanic("NEPTUN RX OWNERSHIP");
}
void M4LabView::stop(){
    if(state_==LabState::Error||state_==LabState::RetiredFault)return;
    if(stream_active_&&!stop_stream()){live_fault();return;}
    if(audio_lease_&&!release_stream_audio()){live_fault();return;}
    if(capture_pending_&&!drain_capture()){live_fault();return;}
    if(owned_&&!f12_owner_.pause(f12_proof())){live_fault();return;}
    disable_live_radio();
    if(stream_fault_flags_){state_=LabState::RetiredFault;sync_run_button();status.set("STREAM FAULT / EXIT");clear_rf();identification.present(Identification::Missing);exit_button.focus();service_ui(true);return;}
    state_=LabState::Stopped;
    status.set("STOPPED / NOT LIVE");clear_rf();identification.present(Identification::Stopped);setup_refresh();start_button.focus();service_ui(true);
}
// Running accepts one request; Stopped is its serialized completion barrier.
// Only the M0 dispatcher sends IPC. No read of the result while M4 owns it.
bool M4LabView::arm_capture(){
    if(capture_pending_||!owned_||!live_quiet_||live_request_==UINT32_MAX||live_block_reason())return false;
    ++live_request_;
    capture_requested_at_=chTimeNow();
    const neptun_config_wire::Request r{0,uint8_t(fpga_rate_?1u:0u),1,0};
    if(!neptun_config_wire::publish(shared_memory.bb_data.data,live_request_,r)||
       !neptun_bt_wire::publish_display(shared_memory.bb_data.data,live_request_,scale_mode_))return false;
    f12_display_.invalidate();
    if(!f12_owner_.begin(live_request_,f12_proof()))return false;
    live_quiet_=false;capture_pending_=true;
    baseband::spectrum_streaming_start();
    return true;
}
bool M4LabView::collect_capture(neptun_rx_result::Status& result,neptun_bt_wire::Result& m,neptun_mod::View& mv){
    if(!capture_pending_||!owned_||live_block_reason())return false;
    // The M4 event may already have completed; the barrier also drains a
    // command whose event has not run. No concurrent shared frame reads.
    baseband::spectrum_streaming_stop();
    capture_pending_=false;
    result=neptun_rx_result::read(shared_memory.bb_data.data,live_request_);
    live_quiet_=shared_memory.baseband_ready&&shared_memory.baseband_message==nullptr&&
        !shared_memory.m4_panic_msg[0]&&neptun_rx_result::quiescent(result);
    if(!live_quiet_)return false;
    tx_perf_.observe(capture_requested_at_,chTimeNow());
    if(result!=neptun_rx_result::Status::Complete){
        rx_perf_.valid=false;dsp_perf_.valid=false;
        return f12_display_.absent(live_request_,live_quiet_)&&
            f12_owner_.finish(live_request_,f12_proof(),neptun::f12::rx_owner::Outcome::Gap,false,chTimeNow());
    }
    if(!neptun_bt_wire::read(shared_memory.bb_data.data,live_request_,m)||
       !neptun_bt_wire::read_mod(shared_memory.bb_data.data,live_request_,mv)||
       (m.clipped&&mv.count)||(!m.clipped&&mv.rails))return false;
    neptun_bt_wire::PerfTicks timing{};
    if(neptun_bt_wire::read_perf(shared_memory.bb_data.data,live_request_,timing)){
        rx_perf_.ticks(timing.rx);dsp_perf_.ticks(timing.dsp);
    }else{rx_perf_.valid=false;dsp_perf_.valid=false;}
    if(m.clipped)return f12_display_.absent(live_request_,live_quiet_)&&
        f12_owner_.finish(live_request_,f12_proof(),neptun::f12::rx_owner::Outcome::Clipped,false,chTimeNow());
    if(m.valid_samples!=(fpga_rate_?2034u:398u))return false;
    return f12_display_.accept(live_request_,fpga_rate_,m.valid_samples,live_quiet_)&&
        f12_owner_.finish(live_request_,f12_proof(),neptun::f12::rx_owner::Outcome::Valid,true,capture_requested_at_);
}
bool M4LabView::drain_capture(){
    if(!capture_pending_)return true;
    neptun_rx_result::Status result=neptun_rx_result::Status::Invalid;
    neptun_bt_wire::Result m{};
    neptun_mod::View mv;
    return collect_capture(result,m,mv);
}
// Reuse the SDK codec controls. Check actual prior stopped/muted clock and
// both I2S DMA channels, rather than assuming the previous audio rate.
static constexpr uint32_t audio_div_mask=1u|(255u<<2)|(1u<<11)|(31u<<24);
static constexpr uint32_t audio_div_word(unsigned divisor){return ((divisor-1u)<<2)|(1u<<11)|(8u<<24);}
static bool audio_dma_quiet(){return !(LPC_GPDMA->CH[2].CONFIG&0x20001u)&&!(LPC_GPDMA->CH[3].CONFIG&0x20001u);}
bool M4LabView::acquire_stream_audio(){
    if(audio_lease_||!owned_||!live_quiet_||!audio_dma_quiet()||
       (LPC_I2S0->DAO&0x801fu)!=0x8009u||!(LPC_I2S0->DAI&8u)||
       (LPC_I2S0->STATE&(15u<<16))||
       LPC_CGU->BASE_AUDIO_CLK.CLK_SEL!=15u||LPC_CGU->BASE_AUDIO_CLK.PD||
       !(LPC_I2S0->DMA2&2u))return false;
    const uint32_t prior=LPC_CGU->IDIVD_CTRL.word&audio_div_mask;
    if(prior==audio_div_word(1))prior_audio_rate_=::audio::Rate::Hz_48000;
    else if(prior==audio_div_word(2))prior_audio_rate_=::audio::Rate::Hz_24000;
    else if(prior==audio_div_word(4))prior_audio_rate_=::audio::Rate::Hz_12000;
    else return false;
    ::audio::set_rate(::audio::Rate::Hz_24000);
    if((LPC_CGU->IDIVD_CTRL.word&audio_div_mask)!=audio_div_word(2)){::audio::set_rate(prior_audio_rate_);return false;}
    audio_lease_=true;::audio::output::start();return true;
}
bool M4LabView::release_stream_audio(){
    if(!audio_lease_)return true;
    if(stream_active_||!live_quiet_||!audio_dma_quiet())return false;
    // DMA TC/retirement does not prove the I2S transmit FIFO is empty.
    // Keep the clock running and the output muted while the FIFO drains.
    ::audio::output::mute();
    const auto drain_at=chTimeNow();
    while(LPC_I2S0->STATE&(15u<<16)){
        if(!audio_dma_quiet()||(LPC_I2S0->DAO&0x8008u)!=0x8000u||
           chTimeNow()-drain_at>=MS2ST(20))return false;
        chThdSleepMilliseconds(1);
    }
    if(!audio_dma_quiet()||(LPC_I2S0->DAO&0x8008u)!=0x8000u)return false;
    ::audio::output::stop();::audio::set_rate(prior_audio_rate_);
    if((LPC_I2S0->DAO&0x8008u)!=0x8008u||!audio_dma_quiet()||
       (LPC_I2S0->STATE&(15u<<16))||
       (LPC_CGU->IDIVD_CTRL.word&audio_div_mask)!=audio_div_word(unsigned(prior_audio_rate_)))return false;
    audio_lease_=false;return true;
}
bool M4LabView::stop_stream(){
    if(!stream_active_)return true;
    stream_stop_stage_=1;
    if(!owned_||!audio_lease_||shared_memory.baseband_message||shared_memory.m4_panic_msg[0])return false;
    ::audio::output::mute();
    baseband::spectrum_streaming_stop();
    const bool record=neptun::f12::stream_wire::read(stream_slot(),live_request_,stream_report_);
    if(record)stream_fault_flags_|=stream_report_.faults;
    const auto result=neptun_rx_result::read(shared_memory.bb_data.data,live_request_);
    const bool retired=record&&(stream_report_.state==neptun::f12::stream_wire::State::Stopped||
        stream_report_.state==neptun::f12::stream_wire::State::RetiredFault);
    live_quiet_=retired&&result==neptun_rx_result::Status::Complete&&shared_memory.baseband_ready&&
        !shared_memory.baseband_message&&!shared_memory.m4_panic_msg[0]&&audio_dma_quiet();
    if(!live_quiet_){
        stream_stop_stage_=!record?2u:!retired?3u:
            result!=neptun_rx_result::Status::Complete?4u:5u;
        return false;
    }
    stream_stop_stage_=0;stream_active_=false;return true;
}
void M4LabView::sample_stream(){
    if(!owned_||!audio_lease_||mode_<2||!fpga_rate_||live_block_reason()||
       portapack::receiver_model.target_frequency()!=center()||
       portapack::receiver_model.sampling_rate()!=4000000u){live_fault();return;}
    if(!stream_active_){
        stream_fault_flags_=stream_stop_stage_=0;
        stream_report_.gaps=stream_report_.clips=stream_report_.underruns=stream_report_.audio_blocks=0;
        if(!live_quiet_||live_request_==UINT32_MAX){live_fault();return;}
        ++live_request_;
        // Keep the immutable four-byte command in application-owned rodata.
        static const neptun_config_wire::Request r __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.f12_stream_request"),used))={0,1,1,1};
        if(!neptun_config_wire::publish(shared_memory.bb_data.data,live_request_,r)){live_fault();return;}
        stream_active_=true;live_quiet_=false;
    }
    const auto before=chTimeNow();const auto previous=stream_report_.sequence;
    const auto prior_gaps=stream_report_.gaps,prior_clips=stream_report_.clips,prior_misses=stream_report_.underruns;
    // While running this message requests one private aggregate snapshot.
    // It does not start another DMA or gate the continuous M4 service.
    baseband::spectrum_streaming_start();
    if(!shared_memory.baseband_ready||shared_memory.baseband_message||shared_memory.m4_panic_msg[0]||
       !neptun::f12::stream_wire::read(stream_slot(),live_request_,stream_report_)){live_fault();return;}
    stream_fault_flags_|=stream_report_.faults;
    if(stream_report_.state!=neptun::f12::stream_wire::State::Running){live_fault();return;}
    tx_perf_.observe(before,chTimeNow());
    neptun_bt_wire::PerfTicks perf{};
    if(neptun_bt_wire::read_perf(shared_memory.bb_data.data,live_request_,perf)){rx_perf_.ticks(perf.rx);dsp_perf_.ticks(perf.dsp);}
    else{rx_perf_.valid=false;dsp_perf_.valid=false;}
    const bool gap_now=stream_report_.gaps!=prior_gaps||stream_report_.underruns!=prior_misses;
    const bool clip_now=stream_report_.clips!=prior_clips;
    captures_=stream_report_.blocks;observed_=stream_report_.audio_blocks;
    valid_blocks_=stream_report_.blocks;invalid_blocks_=stream_report_.clips;gap_blocks_=stream_report_.gaps;
    stream_data_at_=before-stream_report_.age;
    if(stream_report_.sequence&&stream_report_.age<MS2ST(250)&&
       neptun::f12::rx_owner::fresh(stream_data_at_,chTimeNow(),MS2ST(250))){
        if(stream_report_.sequence!=previous||!rf_valid_)render_rf(stream_report_.feature.components.dc_q8,stream_report_.feature.components.ac_q8,stream_report_.peak);
        status.set(clip_now?"RF VALID / CLIP SEEN":gap_now?"RF VALID / GAPS":!stream_report_.audio_blocks?"RF VALID / PCM WAIT":"RF VALID / PCM OUTPUT");
        identification.present(clip_now?Identification::Clip:Identification::Unknown);
    }else{clear_rf(false);status.set(clip_now?"RAIL / REDUCE GAIN":gap_now?"DATA GAP / PCM WAIT":"NO VALID RF DATA");identification.present(clip_now?Identification::Clip:Identification::Missing);}
    render_counts();service_ui();
}
void M4LabView::sample(){
    const auto frame_now=chTimeNow();
    if(!capture_pending_)apply_graphics();
    if(!live_running_){apply_encoder();service_ui();return;}
    if(frame_seen_)frame_perf_.observe(frame_at_,frame_now);
    frame_at_=frame_now;frame_seen_=true;
    if(settling_){
        const auto settled=chTimeNow();
        if(settled-last_<MS2ST(20)){service_ui();return;}
        settle_perf_.observe(last_,settled);settling_=false;
    }
    if(stream_requested_){sample_stream();return;}
    if(!owned_||(!capture_pending_&&!live_quiet_)||live_block_reason()){live_fault();return;}
    const auto& rx=portapack::receiver_model;
    if(rx.target_frequency()!=center()||rx.sampling_rate()!=live_fs()){live_fault();return;}
    const auto batch_started=chTimeNow();
    uint32_t hits=0,sum=0,batch_peak=0;
    bool clip=false,gap=false,stale=false,plot_seen=false;
    uint32_t plot_requested_at=0,hit_requested_at=0;
    plot_live_=false;
    uint16_t rf_peak=0;
    neptun_mod::View mod_latest; // assigned by each valid read before rf_seen is consumed
    unsigned rails=0,raw_total=0;
    for(unsigned k=0;k<8u;++k){
        if(k&&chTimeNow()-batch_started>=MS2ST(12))break;
        if(!capture_pending_&&!arm_capture()){live_fault();return;}
        neptun_rx_result::Status result=neptun_rx_result::Status::Invalid;
        neptun_bt_wire::Result m{};
        neptun_mod::View mv;
        if(!collect_capture(result,m,mv)){live_fault();return;}
        if(result!=neptun_rx_result::Status::Complete){
            neptun_mod::bump(gap_blocks_);gap=true;break;
        }
        if(captures_<999999u)++captures_;
        // Transport was retired and ACKed, but collection does not renew age.
        // Drop an expired complete capture from all live consumers.
        if(!neptun::f12::rx_owner::fresh(capture_requested_at_,chTimeNow(),MS2ST(250))){
            neptun_mod::bump(gap_blocks_);gap=true;stale=true;break;
        }
        rails+=mv.rails;raw_total+=2048u;
        if(m.clipped){neptun_mod::bump(invalid_blocks_);clip=true;continue;}
        neptun_mod::bump(valid_blocks_);
        if(mod_plot.accumulate(mv,index_*4u+mv.zoom,chTimeNow(),phosphor_ticks(),plot_hold_,ph_index_==7u?neptun_mod::energy_weight(m.avg_q8):4u)){mod_latest=mv;plot_seen=true;plot_requested_at=capture_requested_at_;}
        if(m.rf_peak>rf_peak)rf_peak=m.rf_peak;
        if(m.hits)hit_requested_at=capture_requested_at_;
        hits+=m.hits;sum+=m.sum;if(m.peak>batch_peak)batch_peak=m.peak;
    }
    rail_pairs_=rails;rail_total_=raw_total;
    // Same admitted immutable finite snapshot as the scope. No cross-gap
    // moments and no second M0 power aggregation. RF peak is diagnostic only.
    const auto* feature=!gap&&f12_owner_.readable(live_request_,chTimeNow(),MS2ST(250))
        ?f12_display_.read(live_request_):nullptr;
    if(feature)render_rf(feature->components.dc_q8,feature->components.ac_q8,rf_peak);
    else clear_rf(false);
    if(gap){
        status.set(stale?"CAPTURE STALE":"CAPTURE GAP");identification.present(Identification::Missing);
        has_hit_=false;
    }else if(hits){
        const unsigned loss=db_loss(sum,hits),p=db_loss(batch_peak,1);
        if(p<peak_)peak_=p;
        last_hit_=hit_requested_at;has_hit_=true;
        observed_=observed_>999999u-hits?999999u:observed_+hits;
        identification.present(Identification::Match);render_level(loss);
        if(clip){status.set("SYNC / SOME RX CLIPPED");identification.present(Identification::Clip);}
    }else if(clip){
        status.set("RAIL HIT / REDUCE GAIN");identification.present(Identification::Clip);
        has_hit_=false;
    }else if(!has_hit_||chTimeNow()-last_hit_>MS2ST(2000)){
        has_hit_=false;status.set(feature?"VALID RF SNAPSHOT":"WAIT / NO VALID DATA");
        identification.present(feature?Identification::Unknown:Identification::Missing);
    }else{status.set(feature?"VALID RF SNAPSHOT":"WAIT / NO VALID DATA");identification.present(feature?Identification::Recent:Identification::Missing);}
    if(plot_seen)show_mod(mod_latest,clip||gap,plot_requested_at);
    render_counts();
    if(!mode_&&chTimeNow()-last_>=MS2ST(100)){
        index_=(index_+1u)%40u;tune();
        if(!index_){sweep_perf_.observe(sweep_at_,last_);sweep_at_=last_;}
    }else if(mode_==1&&chTimeNow()-last_>=MS2ST(500)){
        index_=index_==0?12u:index_==12?39u:0u;tune();
        if(!index_){sweep_perf_.observe(sweep_at_,last_);sweep_at_=last_;}
    }
    apply_graphics();
    service_ui(gap||clip);
    // One request may run during the following UI paint/idle interval.
    // It is collected as the first member of the next existing batch.
    // Never arm across a tune/settling boundary or after a data gap.
    if(live_running_&&!settling_&&!gap&&live_request_!=UINT32_MAX&& !arm_capture())live_fault();
}
void M4LabView::service_ui(bool force){
    const auto now=chTimeNow();
    if(mod_valid_&&now-last_mod_>=MS2ST(100)){
        last_mod_=now;mod_plot.advance(now,phosphor_ticks(),plot_hold_);
        if(!plot_hold_&&phosphor_ticks()&&now-plot_sample_at_>=phosphor_ticks())clear_mod();
        else{mod_plot.present();render_plot_title(now);mod_title.flush(now,true);mod_stats.flush(now,true);}
    }
    // Freshness is a UI policy, not proof of sample continuity. A finite
    // snapshot may show its min/max trace; its timing remains unavailable.
    const auto* f=stream_active_?(stream_report_.state==neptun::f12::stream_wire::State::Running&&stream_report_.sequence&&neptun::f12::rx_owner::fresh(stream_data_at_,now,MS2ST(250))?&stream_report_.feature:nullptr):
        (f12_owner_.readable(live_request_,now,MS2ST(250))?f12_display_.read(live_request_):nullptr);
    // All live measurements expire with the same private snapshot, including on SET pages.
    if(rf_valid_&&!f){clear_rf(false);force=true;}
    if(!settings_page_){
        const auto* s=f?&f->scope:nullptr;
        const uint32_t seq=f?f->sequence:0u;
        if(seq!=displayed_timing_seq_||(force&&!s)){
            displayed_timing_seq_=seq;scope_plot.present(s);
            time_values.set(!s?"NO VALID WAVEFORM":s->count==398u?"WINDOW 99.5 us":s->count==2034u?"WINDOW 508.5 us":s->count==1536u?"WINDOW 384 us":"WINDOW / UNKNOWN");
        }
        time_values.flush(now,force||!s);
    }
    if(settings_page_>=2u&&(force||now-quality_at_>=MS2ST(250))){quality_at_=now;if(settings_page_==2u)render_quality();else if(settings_page_==7u)render_rail();else render_perf();}
    if(rf_valid_){
        meter.present(true,bar_segments(power_loss_q8(avg_display_)),avg_peak_.value(now));
        act_meter.present(true,act_flash_.value(now),act_peak_.value(now));
    }
    frame_line.flush(now,force);frequency.flush(now,force);status.flush(now,force);
    // Invalidation must not leave a throttled old numeric reading on screen.
    const bool rf_force=force||!rf_valid_;
    level.flush(now,rf_force);act_level.flush(now,rf_force);rf_peak_text.flush(now,rf_force);sync_stats.flush(now,rf_force);
    quality_line.flush(now,force);rail_line.flush(now,force);identification.flush(now,message_ticks(),force);
    if(settings_page_>=3u&&settings_page_!=7u)perf_line.flush(now,force);
    // Measure this service call, not the later Painter/LCD transfer.
    ui_perf_.observe(now,chTimeNow());
}
void M4LabView::render_counts(){
    char line[]="RX 000000 / SYNC 000000";
    if(stream_requested_){line[12]='P';line[13]='C';line[14]='M';line[15]=' ';}
    unsigned n=captures_,h=observed_;
    for(int k=8;k>=3;--k){line[k]=char('0'+n%10u);n/=10u;}
    for(int k=22;k>=17;--k){line[k]=char('0'+h%10u);h/=10u;}
    frame_line.set(std::string_view{line,sizeof(line)-1});
}
void M4LabView::shutdown_owned(){
    if(stream_active_&&!stop_stream()){stream_panic();return;}
    if(audio_lease_&&!release_stream_audio()){stream_panic();return;}
    if(capture_pending_&&!drain_capture()){chDbgPanic("NEPTUN RX OWNERSHIP");return;}
    if(owned_&&!live_quiet_){chDbgPanic("NEPTUN RX OWNERSHIP");return;}
    disable_live_radio();
    if(!owned_)return;
    if(!f12_owner_.begin_exit(f12_proof())){chDbgPanic("NEPTUN RX OWNER EXIT");return;}
    shared_memory.request_m4_performance_counter=0;
    baseband::shutdown();
    neptun_spectrum::barrier();
    if(shared_memory.baseband_ready||shared_memory.baseband_message!=nullptr||
        shared_memory.m4_panic_msg[0]!=0||!channel_empty()){
        chDbgPanic("NEPTUN RX EXIT");return;
    }
    if(!f12_owner_.finish_exit(true)){chDbgPanic("NEPTUN RX OWNER RETIRE");return;}
    owned_=false;
}
void initialize_app(NavigationView& nav){nav.push<M4LabView>();}
// Keep the address object definition after the existing application entry functions.
extern const uint32_t f12_native_slot_address __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.f12_address"),used))=F12_FIXED_ADDRESS;
}
extern "C" {
__attribute__((section(".external_app.app_neptun_ui_lab.application_information"),used))
application_information_t _application_information_neptun_ui_lab={
    (uint8_t*)0,ui::external_app::neptun_ui_lab::initialize_app,
    CURRENT_HEADER_VERSION,VERSION_MD5,"n-BT",
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v,app_location_t::UTILITIES,-1,{'N','M','E','2'},0
};
}
