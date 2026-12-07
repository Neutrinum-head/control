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
#include "lab_features.hpp"
#include "profile_csv.hpp"
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "channel_config.hpp"
#include "config_wire.hpp"
#include "measurement.hpp"
#include "spectrum_module.hpp"
// Fixed-cell widget: no Text::on_select or std::function assignment.
// All input is deferred to the existing root frame handler.
class StableText final:public Widget {
public:
    StableText(Rect r,const char* initial):Widget(r){set(initial);}
    void set(std::string_view s){
        char next[28];
        const size_t len=s.size()>sizeof next?sizeof next:s.size();
        if(!hunter_bench::padded_cell(s.data(),len,next,sizeof next))return;
        bool changed=!valid_;
        for(unsigned i=0;i<sizeof next;++i)if(cache_[i]!=next[i])changed=true;
        if(!changed)return;
        for(unsigned i=0;i<sizeof next;++i)cache_[i]=next[i];
        valid_=true;set_dirty();
    }
    void bind_setting(bool& setup,unsigned& pending,int& delta,unsigned field){
        setup_=&setup;pending_=&pending;delta_=&delta;field_=field;
    }
    void enable_setting(bool enabled){set_focusable(enabled&&setup_!=nullptr);}
    bool on_touch(const TouchEvent event) override {
        if(!setup_||!*setup_||event.type!=TouchEvent::Type::Start)return false;
        if(*pending_!=field_)*delta_=0;
        *pending_=field_;focus();return true;
    }
    bool on_encoder(const EncoderEvent event) override {
        if(!setup_||!*setup_||!event)return false;
        if(*pending_!=field_)*delta_=0;
        *pending_=field_;
        const int d=event>32?32:event<-32?-32:int(event);
        const int sum=*delta_+d;
        *delta_=sum>32?32:sum<-32?-32:sum;
        return true;
    }
    void paint(Painter& painter) override {
        const Rect r=screen_rect();
        const auto& font=style().font;
        const int cw=font.char_width(),lh=font.line_height();
        if(cw<=0||lh<=0||r.height()<lh)return;
        const unsigned width=unsigned(r.width()/cw);
        const unsigned n=width<sizeof cache_?width:sizeof cache_;
        const bool edit=setup_&&*setup_;
        const bool selected=edit&&cache_[0]=='>';
        const auto bg=selected?Color::dark_cyan():Color::black();
        const auto fg=selected?Color::white():Color::cyan();
        const unsigned split=edit&&n>14?14u:n;
        painter.draw_string(Point{r.left(),r.top()},font,fg,bg,std::string_view{cache_,split});
        if(split<n)painter.draw_string(Point{r.left()+int(split)*cw,r.top()},font,
            selected?Color::white():Color::yellow(),bg,std::string_view{cache_+split,n-split});
        if(int(n)*cw<r.width())painter.fill_rectangle(Rect{r.left()+int(n)*cw,r.top(),r.width()-int(n)*cw,r.height()},bg);
    }
private:
    char cache_[28]{};
    bool valid_{false};
    bool* setup_{nullptr};
    unsigned* pending_{nullptr};
    int* delta_{nullptr};
    unsigned field_{0};
};
// Event-only panorama. It never consumes FFT bins or renders a noise trace.
class EventPanorama final:public Widget {
public:
    EventPanorama(){set_parent_rect({4,34,232,66});}
    void observations(const hunter_bench::Event* events,unsigned count,uint32_t session,
                      uint32_t lo,uint32_t hi){
        uint8_t next[hunter_bench::marker_columns];
        hunter_bench::event_markers(events,count,session,lo,hi,next);
        bool changed=false;
        for(unsigned k=0;k<hunter_bench::marker_columns;++k){
            if(marks_[k]!=next[k]){marks_[k]=next[k];changed=true;}
        }
        if(changed)set_dirty();
    }
    void reset_paint(){rendered_=false;set_dirty();}
    void invalidate(){for(auto& mark:marks_)mark=0;reset_paint();}
    void paint(Painter& p) override {
        const auto r=screen_rect();const int ox=r.left(),oy=r.top();
        if(!rendered_){
            p.fill_rectangle(r,Color::black());
            p.draw_rectangle(Rect{ox,oy,232,66},Color::grey());
            for(auto& v:height_)v=0;
            rendered_=true;
        }
        for(unsigned k=0;k<hunter_bench::marker_columns;++k){
            const unsigned height=marks_[k];
            const auto d=hunter_bench::bar_delta(height_[k],height);
            const int x=ox+1+int(k*229/120);
            if(d.erase_count)p.draw_vline(Point{x,oy+64-int(d.erase_from+d.erase_count-1)},int(d.erase_count),Color::black());
            if(d.draw_count)p.draw_vline(Point{x,oy+64-int(d.draw_from+d.draw_count-1)},int(d.draw_count),Color::yellow());
            height_[k]=uint8_t(height);
        }
    }
private:
    uint8_t marks_[hunter_bench::marker_columns]{};
    uint8_t height_[hunter_bench::marker_columns]{};
    bool rendered_{false};
};
class M4LabView final : public View {
public:
    explicit M4LabView(NavigationView& nav);
    M4LabView(const M4LabView&)=delete;
    M4LabView& operator=(const M4LabView&)=delete;
    ~M4LabView() override {shutdown_owned();}
    std::string title() const override {return "n-HUNTER DEV";}
    void focus() override {start_button.focus();}
    void paint(Painter& painter) override {View::paint(painter);panorama.reset_paint();}
private:
    static constexpr uint32_t live_fs=20000000u;
    bool owned_{false},live_running_{false},live_quiet_{false},rx_enabled_{false};
    bool tile_ready_{false},settling_{false},setup_{false},log_view_{false};
    uint32_t live_request_{0},last_{0};
    rf::Frequency saved_center_{0};
    uint32_t saved_rate_{0},saved_bandwidth_{0};
    ReceiverModel::Mode saved_mode_{ReceiverModel::Mode::SpectrumAnalysis};
    uint8_t saved_lna_{0},saved_vga_{0};
    bool saved_amp_{false};
    neptun_config::Channel channel_{},draft_{};
    hunter_bench::Profile profile_{};
    uint8_t draft_delta_db_{hunter_bench::default_delta_db};
    hunter_bench::ProfileKind draft_kind_{hunter_bench::ProfileKind::Custom};
    unsigned edit_field_{0},slot_{0},file_no_{0};
    unsigned pending_setting_{8};int pending_delta_{0};
    uint32_t pass_started_{0},pass_ticks_{0},capture_ticks_{0};
    bool timing_valid_{false},presentation_pending_{false};
    uint32_t last_present_{0};
    neptun_module::Grid grid_{};
    uint64_t tile_index_{0};
    uint8_t bins_[256]{};
    hunter_bench::Background last_bg_{};
    hunter_bench::Event history_[32]{};
    unsigned history_count_{0},log_index_{0};
    hunter_bench::Event recent_[4]{};
    unsigned recent_count_{0},recent_total_{0};
    uint32_t session_{0};
    FIL io_file_{};
    bool sd_fault_{false};
    bool history_full_{false};
    bool layout_known_{false},layout_other_{false};
    const char* live_block_reason() const;
    bool tune_checked(int64_t center);
    void measure_live();
    void disable_live_radio();
    void shutdown_owned();
    void live_fault();
    bool prepare_tile();
    void capture_live();
    void sample();
    void sync_run_button();
    void refresh();
    void edit(int d);
    bool apply();
    void save_profile();
    void load_profile();
    void save_csv();
    void show_log();
    void toggle_log();
    void show_recent();
    void update_panorama();
    void show_settings();
    void show_row(StableText& label,const hunter_bench::Event* e);
    void select_setting(unsigned index);
    void setting_row(StableText& label,unsigned index,const char* name,uint32_t value);
    void show_log_count();
    void show_background();
    void update_timing();
    void present_if_due();
    bool close_file();
    bool make_dir();
    void profile_path(char16_t* p);
    EventPanorama panorama{};
    StableText preview_header{{4,0,232,16},"n-HUNTER STOPPED"};
    StableText range_{{4,17,232,16},""};
    StableText frame_line{{4,104,232,16},"RF EVENTS / LAST SEEN"};
    StableText event_{{4,121,232,16},"NO OBSERVATION"};
    StableText row2_{{4,137,232,16},""};
    StableText row3_{{4,153,232,16},""};
    StableText row4_{{4,169,232,16},""};
    StableText status{{4,190,232,16},"RF OFF"};
    StableText note{{4,208,232,16},"MARKS: SESSION OBS"};
    StableText field_{{4,230,232,16},""};
    Button start_button{{4,260,54,26},"START"};
    Button stop_button{{4,260,54,26},"STOP"};
    Button log_{{62,260,54,26},"LOG"};
    Button cancel_{{62,260,54,26},"BACK"};
    Button exit_button{{178,260,58,26},"EXIT"};
    Button set_{{120,260,54,26},"SET"};
    Button next_{{4,196,72,28},"NEXT"};
    Button minus_{{82,196,72,28},"-"};
    Button plus_{{164,196,72,28},"+"};
    Button save_{{4,228,54,28},"SAVE"};
    Button load_{{62,228,54,28},"LOAD"};
    Button csv_{{120,228,54,28},"CSV"};
    Button clear_{{178,228,58,28},"CLR"};
    MessageHandlerRegistration frame_handler{Message::ID::DisplayFrameSync,[this](const Message* const){sample();}};
};
M4LabView::M4LabView(NavigationView& nav){
    add_children({&preview_header,&range_,&panorama,&frame_line,&event_,&row2_,&row3_,&row4_,&status,&note,&field_,
                  &start_button,&stop_button,&log_,&cancel_,&exit_button,&set_,&next_,&minus_,&plus_,&save_,&load_,&csv_,&clear_});
    draft_=channel_;
    volatile hunter_bench::Profile* initial=&profile_;
    initial->start_khz=channel_.start_khz;initial->stop_khz=channel_.stop_khz;
    initial->lna=channel_.lna;initial->vga=channel_.vga;initial->delta_db=hunter_bench::default_delta_db;
    initial->kind=hunter_bench::ProfileKind::Custom;initial->step_khz=channel_.step_khz;
    start_button.on_select=[this](Button&){measure_live();};
    stop_button.on_select=[this](Button&){disable_live_radio();status.set("STOPPED / NOT LIVE");};
    exit_button.on_select=[&nav](Button&){nav.pop();};
    log_.on_select=[this](Button&){toggle_log();};
    cancel_.on_select=[this](Button&){setup_=false;log_view_=false;refresh();show_recent();start_button.focus();};
    set_.on_select=[this](Button&){
        if(live_running_)return;
        if(setup_){apply();return;}
        setup_=true;draft_=channel_;draft_delta_db_=profile_.delta_db;draft_kind_=profile_.kind;refresh();
    };
    next_.on_select=[this](Button&){if(setup_){edit_field_=(edit_field_+1u)%8u;refresh();}else show_log();};
    minus_.on_select=[this](Button&){edit(-1);};
    plus_.on_select=[this](Button&){edit(1);};
    save_.on_select=[this](Button&){save_profile();};
    load_.on_select=[this](Button&){load_profile();};
    csv_.on_select=[this](Button&){save_csv();};
    clear_.on_select=[this](Button&){if(!live_running_&&!setup_){history_count_=0;log_index_=0;history_full_=false;recent_count_=0;recent_total_=0;panorama.invalidate();note.set("LOG CLEARED");show_log();}};
    range_.bind_setting(setup_,pending_setting_,pending_delta_,0);
    frame_line.bind_setting(setup_,pending_setting_,pending_delta_,1);
    event_.bind_setting(setup_,pending_setting_,pending_delta_,5);
    row2_.bind_setting(setup_,pending_setting_,pending_delta_,2);
    row3_.bind_setting(setup_,pending_setting_,pending_delta_,3);
    row4_.bind_setting(setup_,pending_setting_,pending_delta_,4);
    status.bind_setting(setup_,pending_setting_,pending_delta_,6);
    note.bind_setting(setup_,pending_setting_,pending_delta_,7);
    refresh();sync_run_button();
}
void M4LabView::sync_run_button(){
    const bool other=setup_||log_view_;
    start_button.hidden(other||live_running_);
    stop_button.hidden(other||!live_running_);
    log_.hidden(other);cancel_.hidden(!other);
    set_.hidden(log_view_);
    panorama.hidden(other);
    next_.hidden(!setup_);minus_.hidden(!other);plus_.hidden(!other);
    save_.hidden(!setup_);load_.hidden(!setup_);
    csv_.hidden(!log_view_);clear_.hidden(!log_view_);
    range_.enable_setting(setup_);
    frame_line.enable_setting(setup_);
    event_.enable_setting(setup_);
    row2_.enable_setting(setup_);
    row3_.enable_setting(setup_);
    row4_.enable_setting(setup_);
    status.enable_setting(setup_);
    note.enable_setting(setup_);
    if(layout_known_&&layout_other_==other)return;
    layout_known_=true;layout_other_=other;panorama.reset_paint();set_dirty();
    frame_line.set_parent_rect(other?Rect{4,34,232,16}:Rect{4,104,232,16});
    event_.set_parent_rect(other?Rect{4,52,232,16}:Rect{4,121,232,16});
    row2_.set_parent_rect(other?Rect{4,70,232,16}:Rect{4,137,232,16});
    row3_.set_parent_rect(other?Rect{4,88,232,16}:Rect{4,153,232,16});
    row4_.set_parent_rect(other?Rect{4,106,232,16}:Rect{4,169,232,16});
    status.set_parent_rect(other?Rect{4,126,232,16}:Rect{4,190,232,16});
    note.set_parent_rect(other?Rect{4,146,232,16}:Rect{4,208,232,16});
    field_.set_parent_rect(other?Rect{4,176,232,16}:Rect{4,230,232,16});
}
void M4LabView::refresh(){
    sync_run_button();
    if(setup_){preview_header.set("n-HUNTER SET");show_settings();return;}
    char range[]="0000.000..0000.000M";
    neptun_measure::format_range(range,channel_);range_.set(std::string_view{range});
    if(log_view_){preview_header.set("n-HUNTER LOG");show_log();return;}
    preview_header.set(live_running_?"n-HUNTER ACTIVE":"n-HUNTER STOPPED");
    if(!live_running_){status.set("STOPPED / NOT LIVE");note.set("MARKS: SESSION OBS");}
    show_log_count();
}
void M4LabView::select_setting(unsigned index){
    if(!setup_||live_running_||index>=8)return;
    edit_field_=index;show_settings();
}
void M4LabView::edit(int d){
    if(live_running_)return;
    if(log_view_){log_index_=hunter_bench::log_position(history_count_,log_index_,d);show_log();return;}
    if(!setup_||!d)return;
    const unsigned steps=unsigned(d>32?32:d<-32?32:d<0?-d:d);
    for(unsigned step=0;step<steps;++step){
    if(edit_field_==0||edit_field_==1)neptun_config::edit_draft(draft_,edit_field_,d);
    if(edit_field_==2||edit_field_==3)neptun_config::edit_draft(draft_,edit_field_,d);
    if(edit_field_==4)draft_delta_db_=uint8_t(neptun_config::adjust(draft_delta_db_,d,1,1,80));
    if(edit_field_==5)neptun_config::edit_draft(draft_,9,d);
    if(edit_field_==6)draft_kind_=hunter_bench::ProfileKind((uint8_t(draft_kind_)+(d>0?1u:4u))%5u);
    if(edit_field_==7)slot_=d>0?(slot_+1)%10000u:(slot_?slot_-1:9999u);
    }
    refresh();
}
bool M4LabView::apply(){
    const hunter_bench::Profile p{draft_.start_khz,draft_.stop_khz,draft_.lna,draft_.vga,draft_delta_db_,draft_kind_,draft_.step_khz};
    if(!hunter_bench::valid(p)||!neptun_config::valid_request(draft_)){field_.set("INVALID / EDIT");return false;}
    profile_=p;channel_=draft_;setup_=false;panorama.invalidate();
    recent_count_=0;recent_total_=0;status.set("APPLIED / RF OFF");refresh();show_recent();return true;
}
const char* M4LabView::live_block_reason() const {
    if(shared_memory.m4_panic_msg[0]!=0)return "BLOCK: M4 PANIC";
    if(shared_memory.baseband_ready!=owned_)return "BLOCK: M4 READY";
    if(shared_memory.baseband_message!=nullptr)return "BLOCK: IPC BUSY";
    if(shared_memory.request_m4_performance_counter!=0)return "BLOCK: M4 MODE";
    if(!owned_&&!neptun_spectrum::empty(shared_memory.bb_data.data))return "BLOCK: IPC NOT EMPTY";
    if(portapack::get_antenna_bias())return "BLOCK: BIAS ON";
    if(portapack::persistent_memory::config_converter())return "BLOCK: CONVERTER ON";
    if(portapack::persistent_memory::config_freq_rx_correction()!=0)return "BLOCK: RX CORRECTION";
    return nullptr;
}
bool M4LabView::tune_checked(int64_t center){
    auto& rx=portapack::receiver_model;
    return rx.target_frequency()==center&&rx.sampling_rate()==live_fs;
}
bool M4LabView::prepare_tile(){
    if(!grid_.count()||tile_index_>grid_.count())return false;
    if(tile_index_==grid_.count()){tile_index_=0;pass_started_=chTimeNow();}
    neptun_module::Tile tile{};
    if(!grid_.tile(tile_index_,tile))return false;
    auto& rx=portapack::receiver_model;
    settling_=rx.target_frequency()!=tile.center_hz;
    if(settling_)rx.set_target_frequency(tile.center_hz);
    if(!tune_checked(tile.center_hz))return false;
    last_=chTimeNow();tile_ready_=true;return true;
}
void M4LabView::measure_live(){
    if(live_running_||setup_||log_view_||session_==UINT32_MAX||!neptun_config::valid_request(channel_))return;
    if(const auto* why=live_block_reason()){status.set(why);return;}
    neptun_module::Tile tile{};
    if(!grid_.configure(int64_t(channel_.start_khz)*1000,int64_t(channel_.stop_khz)*1000,
        int64_t(neptun_config::max_khz)*1000,live_fs,256u,10000000u)||
       !grid_.tile(0,tile)){status.set("RANGE ERROR");return;}
    auto& rx=portapack::receiver_model;
    saved_rate_=rx.sampling_rate();saved_bandwidth_=rx.baseband_bandwidth();
    saved_mode_=rx.modulation();saved_lna_=rx.lna();saved_vga_=rx.vga();
    saved_amp_=rx.rf_amp();saved_center_=rx.target_frequency();
    rx.set_target_frequency(tile.center_hz);
    if(rx.target_frequency()!=tile.center_hz){rx.set_target_frequency(saved_center_);status.set("TUNE ERROR");return;}
    if(!owned_){
        baseband::run_image(portapack::spi_flash::image_tag_t{'N','M','E','2'});
        owned_=true;live_quiet_=true;live_request_=0;
    }
    rx.set_modulation(ReceiverModel::Mode::SpectrumAnalysis);
    rx.set_sampling_rate(live_fs);rx.set_baseband_bandwidth(12000000u);
    rx.set_rf_amp(false);rx.set_lna(channel_.lna);rx.set_vga(channel_.vga);rx.set_hidden_offset(0);
    rx.enable();rx_enabled_=true;
    if(!tune_checked(tile.center_hz)){disable_live_radio();status.set("RX MODEL ERROR");return;}
    live_running_=true;tile_index_=0;tile_ready_=true;settling_=true;last_=chTimeNow();
    ++session_;log_index_=0;recent_count_=0;recent_total_=0;panorama.invalidate();show_recent();
    pass_started_=chTimeNow();timing_valid_=false;capture_ticks_=0;
    last_present_=pass_started_;presentation_pending_=false;last_bg_={0,hunter_bench::BackgroundState::Invalid};
    preview_header.set("n-HUNTER ACTIVE");status.set("WAIT FOR FRAME");note.set("MARKS: SESSION OBS");sync_run_button();
}
void M4LabView::disable_live_radio(){
    live_running_=false;tile_ready_=false;settling_=false;presentation_pending_=false;update_panorama();preview_header.set("n-HUNTER STOPPED");recent_total_=0;show_recent();sync_run_button();
    if(!rx_enabled_)return;
    auto& rx=portapack::receiver_model;
    rx.disable();rx_enabled_=false;rx.set_target_frequency(saved_center_);
    rx.set_modulation(saved_mode_);rx.set_sampling_rate(saved_rate_);
    rx.set_baseband_bandwidth(saved_bandwidth_);rx.set_rf_amp(saved_amp_);
    rx.set_lna(saved_lna_);rx.set_vga(saved_vga_);
}
void M4LabView::live_fault(){
    disable_live_radio();live_quiet_=false;status.set("RX OWNERSHIP FAULT");note.set("POWER OFF");
    chDbgPanic("NEPTUN RX OWNERSHIP");
}
void M4LabView::capture_live(){
    if(!owned_||!live_quiet_||live_request_>UINT32_MAX-2u||live_block_reason()){live_fault();return;}
    neptun_module::Tile tile{};
    if(!tile_ready_||!grid_.tile(tile_index_,tile)||!tune_checked(tile.center_hz)){
        disable_live_radio();status.set("RX PLAN ERROR");return;
    }
    tile_ready_=false;
    neptun_spectrum::Frame page{};
    uint32_t tick=0,fft_ticks=0;
    const uint32_t capture_started=chTimeNow();
    for(unsigned i=0;i<2;++i){
        ++live_request_;
        const neptun_config_wire::Request r{0,0,1,uint8_t(i)};
        if(!neptun_config_wire::publish(shared_memory.bb_data.data,live_request_,r)){live_fault();return;}
        live_quiet_=false;baseband::spectrum_streaming_start();
        const auto result=neptun_rx_result::read(shared_memory.bb_data.data,live_request_);
        live_quiet_=shared_memory.baseband_ready&&shared_memory.baseband_message==nullptr&&
            !shared_memory.m4_panic_msg[0]&&neptun_rx_result::quiescent(result);
        if(!live_quiet_){live_fault();return;}
        if(result!=neptun_rx_result::Status::Complete||
           !neptun_spectrum::read(shared_memory.bb_data.data,page)||page.seq!=live_request_||
           (i&&(page.tick!=tick||page.fft_ticks!=fft_ticks))){
            disable_live_radio();event_.set("NOT OBSERVED");status.set("CAPTURE INCOMPLETE");return;
        }
        if(!i){tick=page.tick;fft_ticks=page.fft_ticks;}
        for(unsigned k=0;k<128;++k)bins_[i*128u+k]=page.bars[k];
    }
    capture_ticks_=uint32_t(chTimeNow()-capture_started);
    if(!tune_checked(tile.center_hz)){
        disable_live_radio();status.set("CAPTURE INVALID");return;
    }
    recent_total_=0;
    hunter_bench::FrameAssessment assessment{};
    if(!hunter_bench::assess_frame(bins_,256,64,192,tile.first,tile.end,profile_.delta_db,assessment)){
        last_bg_=assessment.background;
        disable_live_radio();status.set("FEATURE INPUT INVALID");return;
    }
    last_bg_=assessment.background;
    const bool valid=hunter_bench::detect_regions(bins_,256,assessment,
        [&](hunter_bench::Region region){
            hunter_bench::Measurement measured{};
            if(!hunter_bench::measure_region(bins_,256,assessment,region,measured))return false;
            const auto hz=grid_.bin(tile,measured.peak);
            if(hz<0)return false;
            const auto shape=hunter_bench::classify_shape(assessment,region,measured);
            const hunter_bench::Event e{uint64_t(hz)>>11u,tick,measured.level,measured.width,shape,session_,profile_,measured.background};
            bool recorded=false;
            for(unsigned j=0;j<history_count_;++j)
                if(hunter_bench::same_observation(history_[j],e)){recorded=true;break;}
            if(!recorded){
                if(history_count_<32){history_[history_count_++]=e;}else history_full_=true;
            }
            ++recent_total_;
            // Keep last observed rows, not a claim of continuing presence.
            unsigned at=recent_count_;
            for(unsigned j=0;j<recent_count_;++j)if(recent_[j].hz==e.hz){at=j;break;}
            if(at>=4)at=3;
            if(at==recent_count_)++recent_count_;
            for(unsigned j=at;j>0;--j)recent_[j]=recent_[j-1];
            recent_[0]=e;
            return true;
        });
    if(!valid){last_bg_={0,hunter_bench::BackgroundState::Invalid};disable_live_radio();status.set("REGION INVALID");return;}
    update_timing();presentation_pending_=true;++tile_index_;
}
void M4LabView::show_row(StableText& label,const hunter_bench::Event* e){
    char line[29];
    if(e&&hunter_bench::row(*e,line,sizeof line))label.set(std::string_view{line});
    else label.set("");
}
void M4LabView::show_recent(){
    if(setup_||log_view_)return;
    frame_line.set("MHz SHAPE dBFS +dB");
    show_row(event_,recent_count_>0?&recent_[0]:nullptr);
    show_row(row2_,recent_count_>1?&recent_[1]:nullptr);
    show_row(row3_,recent_count_>2?&recent_[2]:nullptr);
    show_row(row4_,recent_count_>3?&recent_[3]:nullptr);
    if(!recent_count_)event_.set("NO OBSERVATION");
}
void M4LabView::update_panorama(){
    panorama.observations(history_,history_count_,session_,channel_.start_khz,channel_.stop_khz);
}
void M4LabView::show_log_count(){
    char line[29];hunter_bench::Line l(line,sizeof line);
    if(l.literal(history_full_?"FULL ":"LOG ")&&l.decimal(history_count_)&&l.literal("/32 TILE ")&&
       l.decimal(recent_total_)&&l.add(0))field_.set(std::string_view{line});
}
void M4LabView::show_background(){
    using State=hunter_bench::BackgroundState;
    if(last_bg_.state==State::Invalid){status.set("BG NOT OBSERVED");return;}
    if(last_bg_.state==State::NoBins){status.set("NO BINS OBSERVED");return;}
    char line[29];hunter_bench::Line l(line,sizeof line);
    const char* suffix=last_bg_.state==State::HeadroomLimited?" NO ROOM":
        last_bg_.state==State::FloorLimited?" FLOOR":" NOM";
    if(l.literal("BG ")&&(last_bg_.code==80||l.add('-'))&&l.decimal(80u-last_bg_.code)&&
       l.literal(" THR +")&&l.decimal(profile_.delta_db)&&l.literal(suffix)&&l.add(0))
        status.set(std::string_view{line});
}
void M4LabView::update_timing(){
    if(tile_index_+1!=grid_.count())return;
    pass_ticks_=uint32_t(chTimeNow()-pass_started_);timing_valid_=true;
}
void M4LabView::present_if_due(){
    if(!presentation_pending_)return;
    const uint32_t now=chTimeNow();
    if(now-last_present_<MS2ST(80))return;
    last_present_=now;presentation_pending_=false;
    show_recent();show_log_count();update_panorama();show_background();
    if(!timing_valid_)return;
    char line[29];hunter_bench::Line l(line,sizeof line);
    if(l.literal("SW ")&&l.decimal(pass_ticks_)&&l.literal("t RX ")&&
       l.decimal(capture_ticks_)&&l.literal("t")&&l.add(0))note.set(std::string_view{line});
}
void M4LabView::toggle_log(){
    if(live_running_||setup_)return;
    log_view_=true;log_index_=hunter_bench::log_position(history_count_,log_index_,0);
    refresh();minus_.focus();
}
void M4LabView::show_log(){
    if(!log_view_||live_running_)return;
    frame_line.set("LOG MHz dBFS +dB *!");
    log_index_=hunter_bench::log_position(history_count_,log_index_,0);
    const unsigned i=log_index_;
    show_row(event_,i<history_count_?&history_[i]:nullptr);
    show_row(row2_,i+1<history_count_?&history_[i+1]:nullptr);
    show_row(row3_,i+2<history_count_?&history_[i+2]:nullptr);
    show_row(row4_,i+3<history_count_?&history_[i+3]:nullptr);
    status.set("HISTORY / NOT LIVE");show_log_count();
    if(i>=history_count_){note.set("EMPTY");return;}
    const auto& e=history_[i];
    char line[29];hunter_bench::Line l(line,sizeof line);
    if(l.literal("#")&&l.decimal(i+1)&&l.literal(" S")&&l.decimal(e.session)&&
       l.literal(" W")&&l.decimal(e.width)&&l.literal(" bins")&&l.add(0))note.set(std::string_view{line});
}
void M4LabView::setting_row(StableText& label,unsigned index,const char* name,uint32_t value){
    char line[29];hunter_bench::Line l(line,sizeof line);
    if(!l.add(edit_field_==index?'>':' ')||!l.literal(name))return;
    while(l.size()<14)if(!l.add(' '))return;
    if(l.decimal(value)&&l.add(0))label.set(std::string_view{line});
}
void M4LabView::show_settings(){
    setting_row(range_,0,"START kHz",draft_.start_khz);
    setting_row(frame_line,1,"STOP kHz",draft_.stop_khz);
    setting_row(event_,5,"STEP kHz",draft_.step_khz);
    setting_row(row2_,2,"LNA dB",draft_.lna);
    setting_row(row3_,3,"VGA dB",draft_.vga);
    setting_row(row4_,4,"THR +dB",draft_delta_db_);
    char line[29];hunter_bench::Line l(line,sizeof line);
    if(l.add(edit_field_==6?'>':' ')&&l.literal("PROFILE")){
        while(l.size()<14)if(!l.add(' '))return;
        if(l.literal(hunter_bench::profile_name(draft_kind_))&&l.add(0))status.set(std::string_view{line});
    }
    setting_row(note,7,"FILE SLOT",slot_);
    field_.set("TAP / DIAL / SET:APPLY");
}
bool M4LabView::close_file(){
    if(f_close(&io_file_)==FR_OK)return true;
    sd_fault_=true;return false;
}
bool M4LabView::make_dir(){
    if(sd_fault_)return false;
    auto rc=f_mkdir(reinterpret_cast<const TCHAR*>(u"/NEPTUN"));
    if(rc!=FR_OK&&rc!=FR_EXIST)return false;
    rc=f_mkdir(reinterpret_cast<const TCHAR*>(u"/NEPTUN/HUNTER"));
    return rc==FR_OK||rc==FR_EXIST;
}
void M4LabView::profile_path(char16_t* p){
    unsigned n=slot_;
    for(int i=22;i>=19;--i){p[i]=char16_t(u'0'+n%10u);n/=10u;}
}
void M4LabView::save_profile(){
    if(live_running_||log_view_)return;
    if(sd_fault_){field_.set("SD FAULT / RESTART");return;}
    if(setup_&&!apply())return;
    uint8_t bytes[hunter_bench::profile_bytes];
    if(!hunter_bench::encode(profile_,bytes,sizeof bytes)||!make_dir()){status.set("PROFILE / SD ERROR");return;}
    char16_t path[]=u"/NEPTUN/HUNTER/P___0000.nh3";
    profile_path(path);
    
    if(f_open(&io_file_,reinterpret_cast<const TCHAR*>(path),FA_WRITE|FA_CREATE_NEW)!=FR_OK){status.set("SLOT EXISTS / SD ERROR");return;}
    UINT written=0;const bool ok=f_write(&io_file_,bytes,sizeof bytes,&written)==FR_OK&&written==sizeof bytes;
    const bool synced=f_sync(&io_file_)==FR_OK,closed=close_file();
    if(!ok||!synced||!closed){status.set("PROFILE INCOMPLETE");return;}
    if(f_open(&io_file_,reinterpret_cast<const TCHAR*>(path),FA_READ)!=FR_OK){
        status.set("PROFILE VERIFY ERROR");return;
    }
    uint8_t check[hunter_bench::profile_bytes];UINT got=0;
    bool verified=f_size(&io_file_)==sizeof check&&
        f_read(&io_file_,check,sizeof check,&got)==FR_OK&&got==sizeof check;
    const bool verified_close=close_file();
    if(verified)for(unsigned i=0;i<sizeof check;++i)if(check[i]!=bytes[i])verified=false;
    status.set(verified&&verified_close?"PROFILE SAVED / VERIFIED":"PROFILE VERIFY ERROR");
}
void M4LabView::load_profile(){
    if(live_running_||log_view_)return;
    if(sd_fault_){field_.set("SD FAULT / RESTART");return;}
    char16_t path[]=u"/NEPTUN/HUNTER/P___0000.nh3";
    profile_path(path);
    if(f_open(&io_file_,reinterpret_cast<const TCHAR*>(path),FA_READ)!=FR_OK){status.set("PROFILE OPEN ERROR");return;}
    uint8_t bytes[hunter_bench::profile_bytes];UINT read=0;
    const bool ok=f_size(&io_file_)==sizeof bytes&&f_read(&io_file_,bytes,sizeof bytes,&read)==FR_OK&&read==sizeof bytes;
    const bool closed=close_file();hunter_bench::Profile p{};
    if(!ok||!closed||!hunter_bench::decode(bytes,sizeof bytes,p)){status.set("PROFILE INVALID");return;}
    draft_=channel_;draft_.start_khz=p.start_khz;draft_.stop_khz=p.stop_khz;draft_.lna=p.lna;draft_.vga=p.vga;
    draft_delta_db_=p.delta_db;draft_kind_=p.kind;draft_.step_khz=p.step_khz;if(apply())status.set("PROFILE LOADED");
}
void M4LabView::save_csv(){
    if(live_running_||setup_||!history_count_)return;
    if(!make_dir()){status.set("CSV DIR ERROR");return;}
    char16_t path[]=u"/NEPTUN/HUNTER/L___0000.csv";
    FRESULT rc=FR_EXIST;
    for(unsigned attempt=0;attempt<128&&file_no_<10000u;++attempt,++file_no_){
        unsigned n=file_no_;
        for(int i=22;i>=19;--i){path[i]=char16_t(u'0'+n%10u);n/=10u;}
        rc=f_open(&io_file_,reinterpret_cast<const TCHAR*>(path),FA_WRITE|FA_CREATE_NEW);
        if(rc!=FR_EXIST)break;
    }
    if(rc!=FR_OK){status.set("CSV OPEN ERROR");return;}++file_no_;
    auto sink=[this](const char* data,size_t size){
        UINT written=0;return f_write(&io_file_,data,size,&written)==FR_OK&&written==size;
    };
    const char* head="frequency_hz,m4_tick,level_dbfs_nominal,background_dbfs_nominal,excess_db_nominal,width_bins,shape,class,quality,session,start_khz,stop_khz,lna_db,vga_db,delta_db,profile_kind,step_khz\n";
    unsigned n=0;while(head[n])++n;
    bool ok=sink(head,n);
    for(unsigned i=0;i<history_count_&&ok;++i)ok=hunter_bench::csv_row(history_[i],sink);
    const bool synced=f_sync(&io_file_)==FR_OK,closed=close_file();
    status.set(ok&&synced&&closed?"CSV SAVED":"CSV INCOMPLETE");
}
void M4LabView::shutdown_owned(){
    disable_live_radio();
    if(!owned_)return;
    if(!live_quiet_){chDbgPanic("NEPTUN RX OWNERSHIP");return;}
    shared_memory.request_m4_performance_counter=0;
    baseband::shutdown();neptun_spectrum::barrier();
    if(shared_memory.baseband_ready||shared_memory.baseband_message!=nullptr||
       shared_memory.m4_panic_msg[0]!=0||!neptun_spectrum::empty(shared_memory.bb_data.data)){
        chDbgPanic("NEPTUN RX EXIT");return;
    }
    owned_=false;
}
void M4LabView::sample(){
    if(pending_setting_<8){const unsigned field=pending_setting_;pending_setting_=8;select_setting(field);}
    if(pending_delta_){const int delta=pending_delta_;pending_delta_=0;if(setup_)edit(delta);}
    if(!live_running_)return;
    present_if_due();
    if(!tile_ready_){
        if(!prepare_tile()){disable_live_radio();status.set("RX PLAN / TUNE ERROR");}
        return;
    }
    if(settling_&&chTimeNow()-last_<MS2ST(20))return;
    capture_live();
    if(live_running_)present_if_due();
}
void initialize_app(NavigationView& nav){nav.push<M4LabView>();}
}
extern "C" {
__attribute__((section(".external_app.app_neptun_ui_lab.application_information"),used))
application_information_t _application_information_neptun_ui_lab={
    (uint8_t*)0,ui::external_app::neptun_ui_lab::initialize_app,
    CURRENT_HEADER_VERSION,VERSION_MD5,"n-HUNTER DEV",
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v,app_location_t::UTILITIES,-1,{'N','M','E','2'},0
};
}
