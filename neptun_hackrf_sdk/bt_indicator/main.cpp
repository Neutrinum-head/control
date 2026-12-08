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
#include <limits>
static_assert(CH_DBG_ENABLED,"fail-stop must not compile out");
namespace ui::external_app::neptun_ui_lab {
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "config_wire.hpp"
#include "bt_wire.hpp"
enum class LabState { Cold, Live, Error, Stopped };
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
    QuietText(Rect r,const char* initial,uint32_t period,uint32_t values=0xffffffffu):LocalWidget(r),period_{period},values_{values}{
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
    bool painted_=false,pending_=false;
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
        const Color bg=selected?Color::yellow():Color::RGB(0x245780);
        const Color fg=selected?Color::black():Color::yellow();
        p.fill_rectangle(r,bg);
        const Style st{style().font,bg,fg};
        unsigned split=0;while(split<length_&&label_[split]!=' ')++split;
        if(split<length_&&(label_[0]=='L'||label_[0]=='V')){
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
    char label_[8]{};
    unsigned length_=0;
    bool tracking_=false,editable_=true;
};
// Two aggregate occupancy plots, never a decoded or symbol-aligned constellation.
class ModPlot final:public LocalWidget {
public:
    ModPlot():LocalWidget(Rect{4,112,232,96}){}
    void clear(){
        if(!active_&&!shown_valid_)return;
        std::memset(density_,0,sizeof(density_));std::memset(shown_,0,sizeof(shown_));
        active_=shown_valid_=false;pending_=true;set_dirty();
    }
    void accumulate(const neptun_mod::View& v,unsigned context,uint32_t now){
        if(!v.count)return;
        if(!active_||context!=context_||now-last_>=MS2ST(500)){
            std::memset(density_,0,sizeof(density_));context_=context;decay_=now;active_=true;
        }
        if(now-decay_>=MS2ST(100)){
            unsigned steps=(now-decay_)/MS2ST(100);if(steps>5u)steps=5u;
            for(unsigned a=0;a<2;++a)for(unsigned j=0;j<1024;++j){
                auto& c=density_[a][j];c=uint8_t(c>steps*13u?c-steps*13u:0u);
            }
            decay_=now;
        }
        for(unsigned a=0;a<2;++a){
            const auto* points=a?v.phase:v.iq;
            for(unsigned j=0;j<neptun_mod::slots;++j){
                const unsigned code=points[j];if(!code)break;
                auto& c=density_[a][code&1023u];const unsigned sum=unsigned(c)+(code>>10);
                c=uint8_t(sum>63u?63u:sum);
            }
        }
        last_=now;
    }
    void present(){
        for(unsigned a=0;a<2;++a)for(unsigned j=0;j<256;++j){
            uint8_t packed=0;
            for(unsigned k=0;k<4;++k){const unsigned v=density_[a][4*j+k];packed|=uint8_t((v?v<8u?1u:v<32u?2u:3u:0u)<<(2*k));}
            shown_[a][j]=packed;
        }
        shown_valid_=true;pending_=pending_||!dirty();set_dirty();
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
                const unsigned k=y*32u+x,shift=2u*(k%4u);
                const unsigned c=(shown_[panel][k/4u]>>shift)&3u,old=(old_[panel][k/4u]>>shift)&3u;
                if(!full&&c==old)continue;
                const auto px=Coord(left+int(x)*3),py=Coord(r.top()+int(31u-y)*3);
                if(!full)p.fill_rectangle(Rect{px,py,3,3},bg);
                if(x==16u)p.fill_rectangle(Rect{Coord(px+1),py,1,3},axis);
                if(!panel&&y==16u)p.fill_rectangle(Rect{px,Coord(py+1),3,1},axis);
                if(c){
                    const Color dot=c==3u?Color::yellow():panel?Color::yellow():Color::green();
                    const Coord size=Coord(c>=2u?2:1);
                    p.fill_rectangle(Rect{Coord(px+1),Coord(py+1),size,size},dot);
                }
            }
        }
        std::memcpy(old_,shown_,sizeof(old_));painted_=true;pending_=false;
    }
private:
    uint8_t density_[2][1024]{},shown_[2][256]{},old_[2][256]{};
    unsigned context_=0;
    uint32_t last_=0,decay_=0;
    bool active_=false,shown_valid_=false,painted_=false,pending_=false;
};
enum class Identification:uint8_t {Stopped,Missing,Unknown,Match,Recent,Clip};
class IdentificationPanel final:public LocalWidget {
public:
    IdentificationPanel():LocalWidget(Rect{4,224,232,16}){}
    void present(Identification v){wanted_=v;}
    void flush(uint32_t now,bool force=false){
        if(wanted_==value_)return;
        if(!force&&wanted_!=Identification::Stopped&&wanted_!=Identification::Missing&&
            wanted_!=Identification::Clip&&now-last_<MS2ST(100))return;
        value_=wanted_;last_=now;set_dirty();
    }
    void paint(Painter& p) override {
        const auto r=screen_rect();
        const auto bg=Color::RGB(0x102436);
        p.fill_rectangle(r,bg);
        const bool match=value_==Identification::Match||value_==Identification::Recent;
        const Style result{style().font,bg,value_==Identification::Clip?Color::red():match?Color::yellow():Color::white()};
        const char* word="RF OFF";
        if(value_==Identification::Missing)word="NO DATA";
        else if(value_==Identification::Unknown)word="UNCLASSIFIED";
        else if(value_==Identification::Match)word="BLE SYNC MATCH";
        else if(value_==Identification::Recent)word="BLE SYNC / HOLD";
        else if(value_==Identification::Clip)word="RAIL / INVALID BLOCK";
        p.draw_string(Point{Coord(r.left()+4),Coord(r.top())},result,std::string_view{word});
    }
private:
    Identification value_=Identification::Stopped,wanted_=Identification::Stopped;
    uint32_t last_=0;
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
    uint32_t live_fs()const{return fpga_rate_?4000000u:20000000u;}
    LabState state_{LabState::Cold};
    bool owned_=false,live_running_=false,live_quiet_=false,rx_enabled_=false;
    bool settling_=false,setup_=false;
    uint32_t live_request_=0,last_=0,last_hit_=0,rf_tick_=0,display_tick_=0;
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
    QuietText frame_line{{4,0,232,16},"RX 000000 / SYNC 000000",250u,0x7e01f8u};
    QuietText frequency{{4,16,232,16},"AUTO / ALL 40 CENTERS",100u,0xfffffff8u};
    QuietText status{{4,32,232,16},"RF OFF",100u};
    QuietText level{{4,48,232,16},"AVG / NO DATA",125u,0xfffffff0u};
    BarMeter meter{{4,64,232,8},false};
    QuietText act_level{{4,72,232,16},"ACT / NO DATA",125u,0xfffffff0u};
    BarMeter act_meter{{4,88,232,8},true};
    QuietText mod_title{{4,96,232,16},"IQ/PH TOP22  --",100u,0xffffe000u};
    ModPlot mod_plot{};
    QuietText mod_stats{{4,208,232,16},"CV2 -- K -- R2 --",100u,0x7878f0u};
    IdentificationPanel identification{};
    uint32_t last_mod_=0;
    bool mod_valid_=false;
    QuietText rf_peak_text{{4,240,232,16},"RF PK --",125u,0xffffffc0u};
    EncoderField mode_field{{4,256,86,22},"AUTO40",&mode_delta_};
    EncoderField lna_field{{92,256,70,22},"LNA 24",&lna_delta_};
    EncoderField vga_field{{164,256,72,22},"VGA 20",&vga_delta_};
    Button start_button{{4,278,72,26},"START"};
    Button stop_button{{4,278,72,26},"STOP"};
    EncoderField rate_field{{82,278,78,26},"20M",&rate_delta_};
    Button exit_button{{164,278,72,26},"EXIT"};
    MessageHandlerRegistration frame_handler{Message::ID::DisplayFrameSync,[this](const Message* const){sample();}};
    bool channel_empty() const {return neptun_spectrum::empty(shared_memory.bb_data.data);}
    const char* live_block_reason() const;
    void start();
    void stop();
    void sample();
    void shutdown_owned();
    void disable_live_radio();
    void live_fault();
    void sync_run_button();
    void setup_refresh();
    void apply_encoder();
    void tune();
    void render_counts();
    void service_ui(bool force=false);
    void clear_mod(){
        mod_valid_=false;mod_plot.clear();
        mod_title.set("IQ/PH TOP22  --");mod_stats.set("CV2 -- K -- R2 --");
        const auto now=chTimeNow();mod_title.flush(now,true);mod_stats.flush(now,true);
    }
    void show_mod(const neptun_mod::View& v,bool clipped){
        if(!v.count)return;
        const auto now=chTimeNow();
        if(mod_valid_&&now-last_mod_<MS2ST(100))return;
        mod_valid_=true;last_mod_=now;mod_plot.present();
        char title[]="IQ/PH TOP22 @0000 OK";
        unsigned mhz=2402u+index_*2u;
        for(int k=16;k>=13;--k){title[k]=char('0'+mhz%10u);mhz/=10u;}
        if(clipped){title[18]='V';title[19]='*';}
        mod_title.set(std::string_view{title,sizeof(title)-1});
        char stats[]="CV2 0.00 K 0.00 R2 0.00";
        const unsigned vals[3]={v.cv2,v.kurt,v.r1sq};
        for(unsigned j=0;j<3;++j){
            const unsigned pos=j==0?4:j==1?11:19,x=vals[j];
            stats[pos]=char('0'+x/100u);stats[pos+2]=char('0'+x/10u%10u);stats[pos+3]=char('0'+x%10u);
        }
        mod_stats.set(std::string_view{stats,sizeof(stats)-1});
        mod_title.flush(now,true);mod_stats.flush(now,true);
    }
    int64_t center() const {
        return int64_t(2402000000u+index_*2000000u);
    }
    void clear_rf(){
        rf_valid_=false;rf_hold_=0;avg_display_=0;act_display_=0;
        avg_peak_.reset();act_peak_.reset();act_flash_.reset();
        level.set("AVG / NO DATA");
        act_level.set("ACT / NO DATA");meter.present(false,0);act_meter.present(false,0);
        rf_peak_text.set("RF PK --");clear_mod();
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
        char av[]="AVG ~-00 dBFS";
        av[6]=char('0'+al/10u);av[7]=char('0'+al%10u);
        level.set(std::string_view{av,sizeof(av)-1});
        char ac[]="ACT ~-00 dBFS";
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
        status.set(std::string_view{value,sizeof(value)-1});
    }
};
M4LabView::M4LabView(NavigationView& nav){
    add_children({&frame_line,&frequency,&status,&level,&meter,&act_level,&act_meter,&mod_title,&mod_plot,&mod_stats,&identification,&rf_peak_text,
                  &mode_field,&lna_field,&vga_field,&start_button,&stop_button,&rate_field,&exit_button});
    start_button.on_select=[this](Button&){start();};
    stop_button.on_select=[this](Button&){stop();};
    exit_button.on_select=[this,&nav](Button&){if(state_!=LabState::Error)nav.pop();};
    sync_run_button();setup_refresh();service_ui(true);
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
    start_button.hidden(live_running_);
    stop_button.hidden(!live_running_);
    mode_field.set_editable(!live_running_);
    lna_field.set_editable(!live_running_);
    vga_field.set_editable(!live_running_);
    rate_field.set_editable(!live_running_);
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
    rate_field.set_text(fpga_rate_?"4M FPGA":"20M");

}
void M4LabView::apply_encoder(){
    if(live_running_||state_==LabState::Error){mode_delta_=lna_delta_=vga_delta_=rate_delta_=0;return;}
    if(!mode_delta_&&!lna_delta_&&!vga_delta_&&!rate_delta_)return;
    if(rate_delta_%2)fpga_rate_=!fpga_rate_;
    const int m=(int(mode_)+mode_delta_)%5;mode_=unsigned(m<0?m+5:m);
    const int l=int(lna_)+8*lna_delta_,v=int(vga_)+2*vga_delta_;
    lna_=uint8_t(l<0?0:l>40?40:l);vga_=uint8_t(v<0?0:v>62?62:v);
    mode_delta_=lna_delta_=vga_delta_=rate_delta_=0;
    setup_refresh();
}
void M4LabView::tune(){
    auto& rx=portapack::receiver_model;
    rx.set_target_frequency(center());
    if(rx.target_frequency()!=center()||rx.sampling_rate()!=live_fs()){live_fault();return;}
    char freq[]="RF 0000 MHz / SCAN";
    unsigned mhz=2402u+index_*2u;
    for(int k=6;k>=3;--k){freq[k]=char('0'+mhz%10u);mhz/=10u;}
    frequency.set(std::string_view{freq,sizeof(freq)-1});
    last_=chTimeNow();settling_=true;
}
void M4LabView::start(){
    if(live_running_||state_==LabState::Error)return;
    apply_encoder();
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
    }
    rx.set_modulation(ReceiverModel::Mode::SpectrumAnalysis);
    rx.set_sampling_rate(live_fs());rx.set_baseband_bandwidth(12000000u);
    rx.set_rf_amp(false);rx.set_lna(lna_);rx.set_vga(vga_);rx.set_hidden_offset(0);
    rx.enable();rx_enabled_=true;live_running_=true;state_=LabState::Live;
    has_hit_=false;peak_=99;observed_=0;captures_=0;render_counts();
    clear_rf();identification.present(Identification::Missing);
    status.set("RX / CHANNEL ENERGY");
    tune();sync_run_button();stop_button.focus();service_ui(true);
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
void M4LabView::live_fault(){
    disable_live_radio();live_quiet_=false;state_=LabState::Error;
    clear_rf();identification.present(Identification::Missing);status.set("RX FAULT / POWER OFF");service_ui(true);
    chDbgPanic("NEPTUN RX OWNERSHIP");
}
void M4LabView::stop(){
    if(state_==LabState::Error)return;
    disable_live_radio();state_=LabState::Stopped;
    status.set("STOPPED / NOT LIVE");clear_rf();identification.present(Identification::Stopped);setup_refresh();start_button.focus();service_ui(true);
}
void M4LabView::sample(){
    if(!live_running_){apply_encoder();service_ui();return;}
    if(settling_&&chTimeNow()-last_<MS2ST(20)){service_ui();return;}
    settling_=false;
    if(!owned_||!live_quiet_||live_request_==UINT32_MAX||live_block_reason()){live_fault();return;}
    const auto& rx=portapack::receiver_model;
    if(rx.target_frequency()!=center()||rx.sampling_rate()!=live_fs()){live_fault();return;}
    const auto batch_started=chTimeNow();
    uint32_t hits=0,sum=0,batch_peak=0;
    bool clip=false,gap=false,rf_seen=false;
    uint16_t rf_peak=0;
    neptun_mod::View mod_latest; // assigned by each valid read before rf_seen is consumed
    uint32_t power_sum=0,act_peak=0,valid_samples=0;
    static_assert(uint64_t(8u)*2034u*32768u<=UINT32_MAX,"batch power bounds");
    for(unsigned k=0;k<8u;++k){
        if(k&&chTimeNow()-batch_started>=MS2ST(12))break;
        if(live_request_==UINT32_MAX){live_fault();return;}
        ++live_request_;
        const neptun_config_wire::Request r{0,uint8_t(fpga_rate_?1u:0u),1,0};
        if(!neptun_config_wire::publish(shared_memory.bb_data.data,live_request_,r)){live_fault();return;}
        live_quiet_=false;
        baseband::spectrum_streaming_start();
        const auto result=neptun_rx_result::read(shared_memory.bb_data.data,live_request_);
        live_quiet_=shared_memory.baseband_ready&&shared_memory.baseband_message==nullptr&&
            !shared_memory.m4_panic_msg[0]&&neptun_rx_result::quiescent(result);
        if(!live_quiet_){live_fault();return;}
        if(result!=neptun_rx_result::Status::Complete){gap=true;break;}
        neptun_bt_wire::Result m{};
        if(!neptun_bt_wire::read(shared_memory.bb_data.data,live_request_,m)){live_fault();return;}
        if(captures_<999999u)++captures_;
        neptun_mod::View mv; // read_mod initializes all fields on success
        if(!neptun_bt_wire::read_mod(shared_memory.bb_data.data,live_request_,mv)||(m.clipped&&mv.count)){live_fault();return;}
        if(m.clipped){clip=true;continue;}
        mod_latest=mv;
        mod_plot.accumulate(mv,index_,chTimeNow());
        rf_seen=true;if(m.rf_peak>rf_peak)rf_peak=m.rf_peak;
        if(m.valid_samples!=(fpga_rate_?2034u:398u)){live_fault();return;}
        power_sum+=m.power_sum;valid_samples+=m.valid_samples;
        if(m.act_q8>act_peak)act_peak=m.act_q8;
        hits+=m.hits;sum+=m.sum;if(m.peak>batch_peak)batch_peak=m.peak;
    }
    if(gap)clear_rf();
    else if(rf_seen&&valid_samples)render_rf(static_cast<uint32_t>((uint64_t(power_sum)*256u+valid_samples/2u)/valid_samples),act_peak,rf_peak);
    else clear_rf();
    if(gap){
        status.set("CAPTURE GAP");identification.present(Identification::Missing);
        has_hit_=false;
    }else if(hits){
        const unsigned loss=db_loss(sum,hits),p=db_loss(batch_peak,1);
        if(p<peak_)peak_=p;
        last_hit_=chTimeNow();has_hit_=true;
        observed_=observed_>999999u-hits?999999u:observed_+hits;
        identification.present(Identification::Match);render_level(loss);
        if(clip)status.set("SYNC / SOME RX CLIPPED");
    }else if(clip){
        status.set("RAIL HIT / REDUCE GAIN");identification.present(Identification::Clip);
        has_hit_=false;
    }else if(!has_hit_||chTimeNow()-last_hit_>MS2ST(2000)){
        has_hit_=false;status.set("NO SYNC IN SNAPSHOTS");
        identification.present(Identification::Unknown);
    }else{status.set("LAST SYNC / HOLD 2s");identification.present(Identification::Recent);}
    if(!gap&&rf_seen)show_mod(mod_latest,clip);
    render_counts();
    if(!mode_&&chTimeNow()-last_>=MS2ST(100)){
        index_=(index_+1u)%40u;tune();
    }else if(mode_==1&&chTimeNow()-last_>=MS2ST(500)){
        index_=index_==0?12u:index_==12?39u:0u;tune();
    }
    service_ui(gap||clip);
}
void M4LabView::service_ui(bool force){
    const auto now=chTimeNow();
    if(mod_valid_&&now-last_mod_>=MS2ST(500))clear_mod();
    if(rf_valid_){
        meter.present(true,bar_segments(power_loss_q8(avg_display_)),avg_peak_.value(now));
        act_meter.present(true,act_flash_.value(now),act_peak_.value(now));
    }
    frame_line.flush(now,force);frequency.flush(now,force);status.flush(now,force);
    level.flush(now,force);act_level.flush(now,force);rf_peak_text.flush(now,force);
    mod_title.flush(now,force);mod_stats.flush(now,force);identification.flush(now,force);
}
void M4LabView::render_counts(){
    char line[]="RX 000000 / SYNC 000000";
    unsigned n=captures_,h=observed_;
    for(int k=8;k>=3;--k){line[k]=char('0'+n%10u);n/=10u;}
    for(int k=22;k>=17;--k){line[k]=char('0'+h%10u);h/=10u;}
    frame_line.set(std::string_view{line,sizeof(line)-1});
}
void M4LabView::shutdown_owned(){
    disable_live_radio();
    if(!owned_)return;
    if(!live_quiet_){chDbgPanic("NEPTUN RX OWNERSHIP");return;}
    shared_memory.request_m4_performance_counter=0;
    baseband::shutdown();
    neptun_spectrum::barrier();
    if(shared_memory.baseband_ready||shared_memory.baseband_message!=nullptr||
        shared_memory.m4_panic_msg[0]!=0||!channel_empty()){
        chDbgPanic("NEPTUN RX EXIT");return;
    }
    owned_=false;
}
void initialize_app(NavigationView& nav){nav.push<M4LabView>();}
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
