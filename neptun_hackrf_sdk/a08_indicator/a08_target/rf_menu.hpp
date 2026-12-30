// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "native_profile.hpp"
#include "native_view.hpp"
#include "ch.h"
#include "ui_receiver.hpp"
#include "ui_textentry.hpp"
// One reusable native menu, editing only the existing stopped-profile draft.
// Raw diagnostics show the last completed block, never a live value after STOP.
namespace ui::external_app::neptun_indicator {
namespace bp=neptun_indicator::band_plan;
namespace rd=neptun_indicator::rf_diag;
namespace ns=neptun_indicator::native_storage;
namespace mr=neptun_indicator::menu_routes;
#if !defined(NEPTUN_RF_CAL_ROLE)
#include "relative_zero.hpp"
#endif
// All live state for one channel. One index calculation per capture, not
// one per independent array; editor sees the same stopped diagnostics.
struct ChannelRuntime {
#if defined(NEPTUN_RF_CAL_ROLE)
    uint64_t cursor{};
    cr::Record record;
    rd::Stats diag{};
    neptun_indicator::auto_range::State range{};
    neptun_indicator::visual_peak::Pair peaks{};
    uint16_t rails{};
    int16_t band{};
    uint32_t timing[7]{};
    bool timing_valid{};
#else
    uint64_t cursor{};
    cr::Record record;
    uint16_t rails{};
    int16_t band{};
    uint32_t timing[7]{};
    bool timing_valid{};
    neptun_indicator::controller_audio::GuardState guard{}; // existing alignment group
    uint32_t physical_blocks{},shared_visits{};
    rd::Stats diag{};
    neptun_indicator::auto_range::State range{};
    neptun_indicator::visual_peak::Pair peaks{};
    neptun_indicator::relative_zero::State relative{};
#endif
    __attribute__((noipa)) ChannelRuntime():record(empty_record()){}
};
struct PreviewPort {
    Meter* meter{};
    LocalButton* control{};
    bool requested{},active{};
#if defined(NEPTUN_RF_CAL_ROLE)
    LocalButton* status{};
    bool calibration{};
#endif
};
#if !defined(NEPTUN_RF_CAL_ROLE)
struct RfScalar {
    uint8_t channel_offset,global_offset;
    uint8_t step,count;
};
static_assert(offsetof(pe::Entry,rf.average)<=UINT8_MAX&&offsetof(ns::General,average)<=UINT8_MAX,"compact RF descriptor offsets");
static_assert(std::is_standard_layout<pe::Entry>::value&&std::is_standard_layout<ns::General>::value,"RF descriptor offsets");
__attribute__((section(".rodata.ui.external_app.neptun_indicator.rf_scalars"),used))
static constexpr RfScalar rf_scalars[]={
    {offsetof(pe::Entry,lna),offsetof(ns::General,lna),8,6},
    {offsetof(pe::Entry,vga),offsetof(ns::General,vga),2,32},
    {0,0,1,1}, // amp is handled as a typed boolean
    {offsetof(pe::Entry,rf.rate),offsetof(ns::General,rate),1,3},
    {offsetof(pe::Entry,rf.dc),offsetof(ns::General,dc),2,2},
    {offsetof(pe::Entry,rf.average),offsetof(ns::General,average),1,4}
};
// UI-owned target, borrowed by the serialized controller only while an
// explicitly requested draft preview is running.
struct ConfigActions {
    bool (*bank)(void*,int){};
    bool (*save)(void*,const ns::General&){};
    unsigned (*current)(void*){};
    bool (*preview)(void*,size_t,PreviewPort*){};
};
void show_owned(NavigationView&,View*);
#if !defined(NEPTUN_RF_CAL_ROLE)
// Keep VERSION independent of suffix merging in the firmware string pool.
__attribute__((section(".rodata.ui.external_app.neptun_indicator.version"),used,aligned(1)))
static constexpr char indicator_version[]="G11-OPT-D18";
#endif
// Explicit app-owned bytes, not a compiler-generated pointer table.
__attribute__((section(".rodata.ui.external_app.neptun_indicator.rf_labels"),used))
static constexpr char rf_labels[]=
    "LNA dB\0"
    "VGA dB\0"
    "RF AMP\0"
    "MAX MS/s\0"
    "APP DC OFFSET\0"
    "SETTLE ms\0"
    "\0"
    "\0"
    "\0"
    "\0"
    "AVG MAX\0"
    "BAND FIT\0"
    "AVG LO dB\0"
    "AVG HI dB\0"
    "ACT LO dB\0"
    "ACT HI dB\0"
    "TONE SQUELCH\0"
    "SOUND\0"
    "MEAN I x2048\0"
    "MEAN Q x2048\0"
    "RMS2 x2048\0"
    "MAX IQ2\0"
    "RAILS/2048\0"
    "BAND dBFS\0"
    "\0"
    "\0"
    "\0"
    "\0"
    "\0"
    "\0"
    "CAL STATUS\0"
    "\0"
    "\0"
    "\0"
    "\0"
    "\0"
    "CH NO\0"
    "CH NAME\0"
    "START Hz\0"
    "STOP Hz\0"
    "MODE\0"
    "CHANNEL\0"
    "EXT ATT dB\0"
    "CAL REF\0"
    "VOLUME\0"
    "LEVEL UNITS\0"
    "VERSION\0"
    "RF DEFAULTS >\0"
    "GENERAL >\0"
    "SCALE >\0"
    "DIAG RF >\0"
    "\0"
    "CAL >\0"
    "CHANNEL >\0"
    "PROFILE >\0"
    "DSP >\0"
    "RF/DSP >\0"
    "ISS/WAIT ms\0"
    "COL/AUD ms\0"
    "GAP/SET ms\0"
    "CAP/DSP ms\0"
    "LAST Fs Hz\0"
    "REC RX/SH\0"
    "DIAG TIME >\0";
__attribute__((section(".rodata.ui.external_app.neptun_indicator.rf_label_offsets"),used))
static constexpr uint16_t rf_label_offsets[]={0,56,115,200,218,253,326,387};
static_assert(sizeof(rf_labels)==475&&sizeof(rf_label_offsets)==16,"label pool compact index");
// Independent compact 64-entry offsets are compile-time only. Prove
// every label offset including all empty slots and invalid fallbacks.
constexpr bool label_offsets_match(){
    constexpr uint16_t previous[]={0,7,14,21,30,44,54,55,56,57,58,66,75,85,95,105,115,128,134,147,160,171,179,190,200,201,202,203,204,205,206,217,218,219,220,221,222,228,236,245,253,258,266,277,285,292,304,312,326,336,344,354,355,361,371,381,387,396,408,419,430,441,452,462};
    for(unsigned i=0;i<64;++i)
        if(mr::label_at(rf_labels,rf_label_offsets,i)!=rf_labels+previous[i])return false;
    return mr::label_at(rf_labels,rf_label_offsets,64)==rf_labels+previous[35]&&
           mr::label_at(rf_labels,rf_label_offsets,UINT32_MAX)==rf_labels+previous[35];
}
static_assert(label_offsets_match(),"all 64 RF label routes preserved");
// Optional cold menu-only size trials. Acquisition, IPC, DSP and loader
// compilation flags stay unchanged. Linked footprint selects the winner.
#if defined(NEPTUN_ZERO_UI_COLD)
#pragma GCC push_options
#if NEPTUN_ZERO_UI_COLD == 1
#pragma GCC optimize ("no-inline-functions-called-once")
#elif NEPTUN_ZERO_UI_COLD == 2
#pragma GCC optimize ("no-inline-small-functions", "no-inline-functions-called-once")
#endif
#endif
class ConfigMenu final:public View {
public:
    ConfigMenu(NavigationView& nav,pe::Editor& editor,pe::Profile& active,ProfileActions actions,size_t index,
           const ChannelRuntime* runtime,bool settings,bool overview,
           const ns::General& general,const ConfigActions& config)
      :nav_(nav),editor_(editor),active_(active),actions_(actions),index_(index),page_index_(settings?0:overview?7:6),runtime_(runtime),
       settings_(settings),general_(general),config_(config){
        if(!editor_.draft()->count&&!settings_)page_index_=7;
        set_style(&normal_);
        bind(edge(0),{4,4,232,16},22,true);edge(0).set_focusable(!settings_);
        for(unsigned i=0;i<6;++i){
            const Coord y=Coord(neptun_indicator::widget_layout::editor_y(false,i));
            const Dim h=Dim(neptun_indicator::widget_layout::editor_h(false));
            auto& l=label_widget(i);l.as_label();place(*this,l,{4,y,116,h},normal_);
            bind(value_widget(i),{122,y,114,h},int16_t(i),true);
        }
        for(unsigned i=0;i<5;++i){
            auto& b=i<4?edge(i+1):cancel_widget();
            const auto& d=neptun_indicator::widget_layout::menu[i];
            bind(b,{Coord(d.x),Coord(d.y),Dim(d.w),Dim(d.h)},d.id,false);
            b.set_text(i==0?"CH-":i==1?"CH+":i==2?"":i==3?"APPLY":"CANCEL");
        }
        bind(preview_button_,{164,4,72,16},12,false);
        preview_button_.hidden(true);preview_button_.set_focusable(false);
        preview_meter_.set_parent_rect({0,24,240,30});add_child(&preview_meter_);
        preview_meter_.hidden(true);
        refresh();
    }
    ~ConfigMenu(){if(!pause_preview(false))chDbgPanic("NEPTUN PREVIEW OWNER");}
    std::string title() const override {return title_value();}
    void focus() override {finish_input();refresh();set_dirty();cancel_widget().focus();}
private:
    NavigationView& nav_;pe::Editor& editor_;pe::Profile& active_;ProfileActions actions_;
    size_t index_{};unsigned page_index_{};
    std::string input_;uint8_t pending_{255};bool input_error_{};
    const ChannelRuntime* runtime_;
    bool settings_{},changed_{},general_changed_{};ns::General general_;const ConfigActions& config_;
    Style normal_{font::fixed_5x8,Color{::neptun::ui_common::dark::background},Color{::neptun::ui_common::dark::primary}};
    Style value_style_{font::fixed_5x8,Color{::neptun::ui_common::dark::background},Color{::neptun::ui_common::dark::accent}};
    // Preserve all 18 objects and their original construction order:
    // five edge controls, six labels, six values, cancel.
    LocalButton widgets_[18],preview_button_;
    Meter preview_meter_;
    PreviewPort preview_{&preview_meter_,&preview_button_,false,false};
    bool preview_layout_{};
    LocalButton& edge(unsigned i){return widgets_[i];}
    LocalButton& label_widget(unsigned i){return widgets_[5+i];}
    LocalButton& value_widget(unsigned i){return widgets_[11+i];}
    LocalButton& cancel_widget(){return widgets_[17];}
    void bind(LocalButton& b,Rect r,int16_t id,bool value){
        place_button(*this,b,r,id,normal_,this,select,value?rotate:nullptr);
    }
    static void select(void* p,LocalButton& b){static_cast<ConfigMenu*>(p)->action(b.id,1);}
    static void rotate(void* p,LocalButton& b,int32_t delta){
        auto& self=*static_cast<ConfigMenu*>(p);if(!delta||self.cal_page())return;
        if(b.id==22&&!self.settings_){self.change_profile(delta);return;}
        if(self.settings_||self.page_index_==0||self.page_index_==2||self.page_index_==8||(self.page_index_==6&&b.id>=4))self.action(b.id,delta);
    }
    static __attribute__((noipa)) void number(LocalButton& b,uint32_t n){
        char text[11];*pe::append_u32(text,n)=0;b.set_text(text);
    }
    static __attribute__((noipa)) void decimal(LocalButton& b,int16_t x){
        char s[8];neptun_indicator::local_format::decimal(x,s);b.set_text(s);
    }
    __attribute__((noipa)) pe::Entry& item(){return editor_.draft()->entries[index_];}
    // RF defaults and channel fields have identical legal encodings. This
    // single function handles both read and signed encoder update.
    __attribute__((noipa)) unsigned rf_value(unsigned n,int delta){
        if(n==2){
            const bool on=settings_?general_.amp!=0:item().amp;
            if(delta){if(settings_)general_.amp=uint8_t(!on);else item().amp=!on;}
            return delta?!on:on;
        }
        if(n==5){
            auto& v=settings_?general_.settle_ms:item().settle_ms;
            if(delta)v=uint16_t(mr::bounded(v,delta,pe::settle_min,200));
            return v;
        }
        const unsigned k=n==10?5:n;
        if(k>=6)return 0;
        const auto& field=rf_scalars[k];
        auto* p=settings_?reinterpret_cast<uint8_t*>(&general_)+field.global_offset:
            reinterpret_cast<uint8_t*>(&item())+field.channel_offset;
        // The legacy AUTO (0) and OFF (1) encodings remain readable.
        // A deliberate edit cycles only between NORMAL (0) and OFFSET (2).
        if(n==4)delta&=1;
        if(delta)*p=uint8_t(field.step*mr::wrap(*p/field.step,delta,field.count));
        return *p;
    }
    // Shared edit completion: redraw only the descriptor's dependent rows.
    // Full refresh remains mandatory for navigation and returned keyboard input.
    void edited(bool general,uint8_t rows){
        if(general)general_changed_=true;else changed_=true;
        refresh(rows);
    }
    static __attribute__((noipa)) const char* label(unsigned n){return mr::label_at(rf_labels,rf_label_offsets,n);}
    void show_diag(unsigned n,LocalButton& b,const rd::Stats& d){
        if(n==23){decimal(b,runtime_[index_].band);return;}
        static_assert(std::is_standard_layout<rd::Stats>::value&&
            offsetof(rd::Stats,sum_i)==0&&offsetof(rd::Stats,sum_q)==4&&
            offsetof(rd::Stats,sum_power)==8&&offsetof(rd::Stats,peak_power)==12&&
            offsetof(rd::Stats,rails)==16&&offsetof(rd::Stats,rate)==20&&
            offsetof(rd::Stats,capture_ms)==24&&offsetof(rd::Stats,dsp_ms)==28,"ADC field offsets");
        // Exact raw moments, not rounded display estimates. MEAN I/Q
        // = signed sums/2048; RMS = sqrt(sum_power/2048); MAX = sqrt(peak_power).
        uint32_t v;
        std::memcpy(&v,reinterpret_cast<const uint8_t*>(&d)+4*(n-18),sizeof v);
        char value[12];char* out=value;
        if(n<20&&v>INT32_MAX){*out++='-';v=0u-v;}
        *pe::append_u32(out,v)=0;b.set_text(value);
    }
    __attribute__((noipa,optimize("no-jump-tables","no-tree-switch-conversion")))
    void show_info(unsigned n,LocalButton& b,bool diag_valid){
        if(n>=18&&n<=23){
            if(diag_valid)show_diag(n,b,runtime_[index_].diag);else b.set_text("---");
            return;
        }
        const auto& e=item();const auto& s=e.settings;
        const char* text;
        switch(n){
        case 11:{
            const auto width=s.range.stop-s.range.start;
            const auto* draft=editor_.draft();
            const auto choice=bp::bank_rate(draft->entries,draft->count,false);
            auto rf=e.rf;rf.rate=choice&3u;
            text=uint64_t(width)>bp::max_width(rf)?"SCAN / LAST TILE":
                uint64_t(width)<bp::min_width(rf)?"MIN BW":choice<4&&choice!=e.rf.rate?"AUTO RATE":"OK";break;
        }
        default:text="---";break;
        }
        b.set_text(text);
    }
    // All values belong to the same stopped channel snapshot. Pair fields
    // use one bounded formatter; no new measurement or polling.
    __attribute__((noipa)) void show_timing(unsigned i,LocalButton& b,bool diag_valid){
        const auto& state=runtime_[index_];
        char pair[24];
        const auto& t=state.timing;
        if(i==3||i==4){
            if(!diag_valid){b.set_text("---");return;}
            if(i==4){number(b,state.diag.rate);return;}
            neptun_indicator::local_format::unsigned_pair(pair,state.diag.capture_ms,rd::dsp_timing(state.diag.dsp_ms));
        }else{
            if(!state.timing_valid){b.set_text("---");return;}
            if(i==5){
                pair[0]=t[5]?'R':' ';pair[1]=' ';
                neptun_indicator::local_format::unsigned_pair(pair+2,state.physical_blocks,state.shared_visits);
            }else if(i==1){
                char timing[10];
                neptun_indicator::local_format::timing_pair(t[2],t[6]&~rd::audio_acknowledged_bit,timing);
                b.set_text(timing);return;
            }else{
                const unsigned k=i?3:0;
                neptun_indicator::local_format::unsigned_pair(pair,t[k],t[k+1]);
            }
        }
        b.set_text(pair);
    }
    bool has_channel()const{return index_<editor_.draft()->count;}
    bool cal_page()const{return settings_&&page_index_==5;}
    bool preview_allowed()const{return config_.preview&&!settings_&&page_index_!=7&&has_channel();}
    // Called before every edit, bank change, APPLY/CANCEL or destruction.
    // The draft is never modified while the controller borrows its entry.
    bool pause_preview(bool retain){
        const bool wanted=preview_.requested;
        if(preview_.active&&(!config_.preview||!config_.preview(actions_.context,index_,nullptr)))return false;
        preview_.requested=retain&&wanted;
        return true;
    }
    void preview_layout(bool show){
        if(preview_layout_==show)return;
        preview_layout_=show;
        preview_button_.hidden(!show);preview_button_.set_focusable(show);
        preview_meter_.hidden(!show);
        edge(0).set_parent_rect({4,4,Dim(show?156:232),16});
        const Dim h=Dim(neptun_indicator::widget_layout::editor_h(show));
        const Coord step=Coord(neptun_indicator::widget_layout::editor_y(show,1)-neptun_indicator::widget_layout::editor_y(show,0));
        Coord y=Coord(neptun_indicator::widget_layout::editor_y(show,0));
        for(unsigned i=0;i<6;++i,y+=step){
            label_widget(i).set_parent_rect({4,y,116,h});
            value_widget(i).set_parent_rect({122,y,114,h});
        }
        // The SDK only dirties the new child rectangle; clear old pixels once.
        set_dirty();
    }
    void resume_preview(bool allowed){
        if(!allowed){if(!pause_preview(false))chDbgPanic("NEPTUN PREVIEW OWNER");return;}
        if(preview_.requested&&!preview_.active){
            if(!config_.preview(actions_.context,index_,&preview_)){
                preview_.requested=false;
                preview_button_.set_text("PREVIEW FAIL");return;
            }
        }
        preview_button_.set_text(preview_.active?"STOP PREVIEW":"PREVIEW");
    }
    void finish_input(){
        if(pending_==255)return;
        if(!pause_preview(true))chDbgPanic("NEPTUN PREVIEW OWNER");
        const unsigned field=pending_;pending_=255;
        const bool ok=field==0?editor_.rename(input_)==pe::Result::Ok:
                               has_channel()&&item().name.assign(input_);
        input_.clear();
        if(!ok)input_error_=true;else changed_=true;
    }
    static void assign_text(std::string& target, std::string_view text) {
        target.assign(text.data(), text.size());
    }
    void prompt(unsigned field){
        if(field&&!has_channel())return;
        if(field>=2){
            const auto& range=item().settings.range;
            auto* keypad=new FrequencyKeypadView(nav_,field==2?range.start:range.stop);
            keypad->on_changed=[this,field](rf::Frequency hz){
                if(!has_channel()||hz<0||hz>7000000000LL){input_error_=true;return;}
                auto& range=item().settings.range;
                auto& bound=field==2?range.start:range.stop;
                // Stock MHz prefill shows four decimals (100 Hz steps).
                // Done on the displayed value must not round a saved Hz value.
                if(hz==bound||hz==bound-bound%100)return;
                if(!pause_preview(true))chDbgPanic("NEPTUN PREVIEW OWNER");
                bound=hz;
                changed_=true;
            };
            show_owned(nav_,keypad);
            return;
        }
        assign_text(input_,field==0?editor_.draft()->name.text():item().name.text());
        pending_=uint8_t(field);
        text_prompt(nav_,input_,31u,ENTER_KEYBOARD_MODE_ALPHA);
    }
    void manage_row(unsigned i,const pe::Profile* d,LocalButton& b){
        char name[]="CH 1";name[3]=char('1'+i);label_widget(i).set_text(name);
        b.set_text(i<d->count?d->entries[i].name.text():std::string_view{"---",3});
    }
    // The existing single route byte is the descriptor. No dynamic kind
    // classifier or repeated row/availability flags in the field ABI.
    // A nonnull destination means read; nullptr means authorized edit.
    // Only the serialized menu owner may invoke the edit path.
    __attribute__((noipa)) bool field_io(unsigned n,LocalButton* b,int delta){
        const char* text;
        if(n<=5||n==10){
            const unsigned v=rf_value(n,b?0:delta);
            if(!b)return true;
            if(n==2)text=v?"ON":"OFF";
            else if(n==4)text=v==2?"OFFSET":"NORMAL";
#if !defined(NEPTUN_RF_CAL_ROLE)
            else if(n==5&&!v)text="0.5";
#endif
            else {number(*b,n==3?20u>>v:n==10?1u<<v:v);return true;}
        }else if(n>=42&&n<=46){
            if(n==42){
                auto& v=general_.external_att_tenths;
                if(b)decimal(*b,int16_t(v));else v=uint16_t(mr::bounded(v,delta,0,1000));
                return true;
            }else if(n==43){
                auto& v=general_.reference;
                if(!b){v^=1;return true;}
                text=v?"ATT INPUT":"RX INPUT";
            }else if(n==44){
                auto& v=general_.volume;
                if(b)number(*b,v);else v=uint8_t(mr::bounded(v,delta,0,99));
                return true;
            }else{if(!b)return false;
#if defined(NEPTUN_RF_CAL_ROLE)
                text=n==45?"dBFS / RAW":"G05";
#else
                text=n==45?"dBFS / RAW":indicator_version;
#endif
            }
        }else{
            if(!((n>=12&&n<=17)||(n>=37&&n<=41)))return false;
            auto& e=item();auto& s=e.settings;
            if(n<=16){
                if(b){
                    const auto& scale=n<14?s.avg_scale:s.act_scale;
                    const double value=n==16?s.tone_scale.squelch:(n&1)?cal::high(scale):scale.low;
                    int16_t q;
                    if(cal::display_db10(value,n!=16,q))decimal(*b,q);else b->set_text("---");
                }else if(n==16)cal::edit_squelch(s.tone_scale.squelch,delta);
                else cal::edit_endpoint(n<14?s.avg_scale:s.act_scale,(n&1)!=0,delta);
                return true;
            }
            if(n>=37&&n<=39){
                if(!b){prompt(n-36);return false;}
                if(n==37)b->set_text(e.name.text());
                else {
                    char digits[10];
                    const char* end=pe::append_rf_hz(digits,n==38?s.range.start:s.range.stop);
                    b->set_text(std::string_view{digits,size_t(end-digits)});
                }
                return true;
            }
            if(n==40){
                if(!b){s.mode=mr::wrap(s.mode==pe::c::Mode::Guard,delta,2)?pe::c::Mode::Guard:pe::c::Mode::Manual;return true;}
                text=s.mode==pe::c::Mode::Guard?"GUARD":"MANUAL";
            }else{
                auto& on=n==17?s.audio:e.enabled;
                if(!b){on=!on;return true;}
                text=on?"ON":"OFF";
            }
        }
        // All paths here are read-only and have a non-null destination.
        b->set_text(text);
        return true;
    }
    void change_profile(int delta){
        if(!pause_preview(false))return;
        finish_input();
        if(changed_){edge(0).set_text("APPLY / CANCEL FIRST");return;}
        if(!config_.bank||!config_.bank(actions_.context,delta)){edge(0).set_text("PROFILE READ FAILED");return;}
        index_=0;page_index_=7;refresh();
    }
    __attribute__((noipa)) void refresh_title(const pe::Profile* draft,uint8_t attr,bool diag_valid){
        const bool channel_nav=attr&mr::ChannelNav;
        const char* title_text;char line[40];
        if(input_error_)title_text="INVALID INPUT";
        else if(settings_&&!channel_nav)title_text=page_index_==5?"ZERO / 50 OHM":"SET / DEFAULTS";
        else if((attr&mr::Timing)&&diag_valid&&runtime_[index_].timing_valid&&!runtime_[index_].guard.level){
            const auto& state=runtime_[index_];
            const unsigned mode=rd::tone_mode(state.diag.dsp_ms);
            const unsigned hz=rd::tone_hz(state.diag.dsp_ms);
            line[0]='C';line[1]='H';line[2]=char('1'+index_);line[3]=' ';
            line[4]=mode==0?'S':'M';
            line[5]=' ';
            auto* end=pe::append_u32(line+6,hz);
            *end++=' ';*end++=(state.timing[6]&rd::audio_acknowledged_bit)?'+':'-';
            *end=0;title_text=line;
        }
        else if(draft->count!=ns::channel_slots)title_text="LEGACY >6 / F16";
        else {
            if(settings_){
                line[0]='C';line[1]='H';line[2]=char('1'+index_);line[3]=' ';
            }else bank_prefix(line,config_.current?config_.current(actions_.context):0);
            const auto name=settings_?draft->entries[index_].name.text():draft->name.text();
            // Name::text() validates length < 32; line has 35 payload bytes.
            const size_t n=name.size();
            if(n)std::memcpy(line+4,name.data(),n);
            line[4+n]=0;title_text=line;
        }
        edge(0).set_text(title_text);
    }
    __attribute__((noipa)) void refresh(uint8_t mask=63){
        const auto* draft=editor_.draft();if(!draft)return;
        if(input_error_||index_>=draft->count)mask=63;
        const bool full=mask==63;
        if(index_>=draft->count)index_=0;
        const uint8_t attr=mr::attributes(settings_,page_index_);
        const bool channel_nav=attr&mr::ChannelNav;
        const bool has=index_<draft->count;
        // Reuse the same stopped diagnostic validity for title and rows.
        const bool diag_valid=(attr&(mr::Diagnostic|mr::Timing))&&has&&rd::valid(runtime_[index_].diag);
        refresh_title(draft,attr,diag_valid);
        input_error_=false;
        const bool show_preview=preview_allowed();
        if(full){
            edge(3).set_text(label(page_index_==9?63:page_index_==0&&!settings_?56:47+page_index_));
            if(edge(1).hidden()==channel_nav||edge(2).hidden()==channel_nav)set_dirty();
            for(unsigned i=1;i<=2;++i){
                auto& control=edge(i);
                control.set_focusable(channel_nav);control.hidden(!channel_nav);
            }
            preview_layout(show_preview);
        }
        const bool general=attr&mr::General;
        const bool overview=attr&mr::Overview;
        for(unsigned i=0;i<6;++i){
            if(!(mask&(1u<<i)))continue;
            auto& b=value_widget(i);
            const auto code=mr::route(settings_,page_index_,i);
            const unsigned n=mr::field(code);
            const bool available=general||(overview?i<draft->count:has);
            if(full){
                const bool editable=mr::editable(code)&&available;
                b.set_focusable(editable);
                label_widget(i).set_style(editable?&value_style_:&normal_);
                if(!overview)label_widget(i).set_text(label(n));
            }
            const char* text;
            if(n==mr::blank)text="";
            else if(overview){manage_row(i,draft,b);continue;}
            else if(n==36){number(b,unsigned(index_+1));continue;}
            else if(attr&mr::Cal)text="ZERO";
            else if(!available)text="---";
            else if(attr&mr::Timing){show_timing(i,b,diag_valid);continue;}
            else{if(!field_io(n,&b,0))show_info(n,b,diag_valid);continue;}
            b.set_text(text);
        }
        resume_preview(show_preview);
    }
    __attribute__((noipa,optimize("no-jump-tables","no-tree-switch-conversion")))
    void action(int id,int delta){
        if(cal_page()){
            if(preview_.active){
                if(id!=0&&id!=10)return;
                if(!pause_preview(false)||id==0)return;
            }else if(id==0){
                if(!config_.preview||!actions_.stopped||!actions_.stopped(actions_.context))return;
                preview_.control=&value_widget(0);
                if(!config_.preview(actions_.context,ns::channel_slots,&preview_))preview_.control->set_text("ZERO BLOCKED");
                return;
            }
        }
        if(id==12){
            if(!preview_allowed())return;
            if(preview_.requested||preview_.active){if(!pause_preview(false))return;}
            else preview_.requested=true;
            refresh();return;
        }
        // Page-only navigation cannot mutate the borrowed entry. Keep the
        // active preview only when the destination also permits preview.
        const bool keep_preview=id==8&&preview_.active&&pending_==255&&editor_.draft()&&
            preview_allowed()&&mr::next(settings_,page_index_)!=7;
        if(!keep_preview&&!pause_preview(id!=9&&id!=10))return;
        const bool had_input=pending_!=255;
        finish_input();
        const auto* draft=editor_.draft();if(!draft)return;
        if(id==9||id==10){
            bool applied=false;
            if(id==9){
                if(!actions_.stopped||!actions_.stopped(actions_.context)){edge(0).set_text("STOP REQUIRED");return;}
                if(draft->count!=ns::channel_slots){edge(0).set_text("LEGACY >6 / F16");return;}
                if(settings_&&general_changed_&&(!config_.save||!config_.save(actions_.context,general_))){edge(0).set_text("SET SAVE FAILED");return;}
                applied=!settings_&&changed_;
                if(applied&&editor_.commit(active_,true)!=pe::Result::Ok){edge(0).set_text("INVALID SETTINGS");return;}
            }
            if(!applied)editor_.cancel();
            if(actions_.finished)actions_.finished(actions_.context,applied);
            return;
        }
        if(id==22){if(!settings_)prompt(0);return;}
        if(id==6||id==7){
            if(draft->count&&mr::channel_nav(settings_,page_index_)){
                // Normal refresh keeps index in range; retain the original
                // modulo recovery if an inconsistent index ever arrives.
                index_=index_<draft->count?mr::channel_step(index_,draft->count,id==6):
                    (index_+draft->count+(id==6?draft->count-1:1))%draft->count;
            }
            refresh();return;
        }
        if(id==8){
            page_index_=mr::next(settings_,page_index_);
            refresh();return;
        }
        if(id<0||id>=6)return;
        const unsigned row=unsigned(id);
        const auto code=mr::route(settings_,page_index_,row);
        if(!mr::editable(code))return;
        const unsigned n=mr::field(code);
        const bool general=settings_&&page_index_<2;
        if(page_index_==7){
            if(draft->count==ns::channel_slots&&row<draft->count){index_=row;page_index_=6;refresh();}
            return;
        }
        if(!general&&!has_channel())return;
        if(page_index_==6&&draft->count!=ns::channel_slots)return;
        if(field_io(n,nullptr,delta))edited(general,had_input?63:mr::dirty_rows(code,row));
    }
};
#if defined(NEPTUN_ZERO_UI_COLD)
#pragma GCC pop_options
#endif
#endif
}
