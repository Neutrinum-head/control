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
class SpectrumPlot final:public Widget {
public:
    SpectrumPlot(){set_parent_rect({4,34,232,90});}
    bool configure_trace(const neptun_module::Grid& g){
        set_dirty();return trace_.configure(g,columns_,120)&&trace_.begin_pass();
    }
    neptun_module::Trace& trace(){return trace_;}
    void live_changed(){set_dirty();}
    void invalidate(){trace_.freeze();for(auto& c:columns_)c.valid=false;set_dirty();}
    void paint(Painter& p) override {
        const auto r=screen_rect();const int ox=r.left(),oy=r.top();
        p.fill_rectangle(r,Color::black());
        p.draw_rectangle(Rect{ox,oy,232,90},Color::grey());
        for(unsigned k=0;k<120;++k){
            const auto& c=columns_[k];
            if(!c.valid||c.generation!=trace_.generation())continue;
            const int h=int(c.level)*86/80;
            if(h)p.draw_vline(Point{ox+1+int(k*229/120),oy+88-h},h,Color::cyan());
        }
    }
private:
    neptun_module::Trace trace_{};
    neptun_module::Column columns_[120]{};
};
class M4LabView final : public View {
public:
    explicit M4LabView(NavigationView& nav);
    M4LabView(const M4LabView&)=delete;
    M4LabView& operator=(const M4LabView&)=delete;
    ~M4LabView() override {shutdown_owned();}
    std::string title() const override {return "n-HUNTER DEV";}
    void focus() override {start_button.focus();}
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
    uint8_t draft_threshold_{30};
    hunter_bench::ProfileKind draft_kind_{hunter_bench::ProfileKind::Custom};
    unsigned edit_field_{0},slot_{0},file_no_{0};
    neptun_module::Grid grid_{};
    uint64_t tile_index_{0};
    uint8_t bins_[256]{};
    hunter_bench::Event history_[32]{};
    unsigned history_count_{0},log_index_{0};
    hunter_bench::Event recent_[4]{};
    unsigned recent_count_{0},recent_total_{0};
    uint32_t session_{0};
    FIL io_file_{};
    bool history_full_{false};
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
    void apply();
    void save_profile();
    void load_profile();
    void save_csv();
    void show_log();
    void toggle_log();
    void show_recent();
    void show_settings();
    void show_row(Text& label,const hunter_bench::Event* e);
    void show_log_count();
    bool make_dir();
    void profile_path(char16_t* p);
    SpectrumPlot plot{};
    Text preview_header{{4,0,232,16},"n-HUNTER / BENCH"};
    Text range_{{4,17,232,16},""};
    Text frame_line{{4,126,232,16},"MHz SHAPE dBFS QUALITY"};
    Text event_{{4,143,232,16},"NO OBSERVATION"};
    Text row2_{{4,159,232,16},""};
    Text row3_{{4,175,232,16},""};
    Text row4_{{4,191,232,16},""};
    Text status{{4,207,232,16},"RF OFF"};
    Text note{{4,224,232,16},"NOMINAL / UNCAL"};
    Text field_{{4,241,232,16},""};
    Button start_button{{4,278,54,26},"START"};
    Button stop_button{{4,278,54,26},"STOP"};
    Button log_{{62,278,54,26},"LOG"};
    Button cancel_{{62,278,54,26},"BACK"};
    Button exit_button{{178,278,58,26},"EXIT"};
    Button set_{{120,278,54,26},"SET"};
    Button next_{{4,212,72,28},"NEXT"};
    Button minus_{{82,212,72,28},"-"};
    Button plus_{{164,212,72,28},"+"};
    Button save_{{4,244,54,28},"SAVE"};
    Button load_{{62,244,54,28},"LOAD"};
    Button csv_{{120,244,54,28},"CSV"};
    Button clear_{{178,244,58,28},"CLR"};
    MessageHandlerRegistration frame_handler{Message::ID::DisplayFrameSync,[this](const Message* const){sample();}};
};
M4LabView::M4LabView(NavigationView& nav){
    add_children({&preview_header,&range_,&plot,&frame_line,&event_,&row2_,&row3_,&row4_,&status,&note,&field_,
                  &start_button,&stop_button,&log_,&cancel_,&exit_button,&set_,&next_,&minus_,&plus_,&save_,&load_,&csv_,&clear_});
    draft_=channel_;
    volatile hunter_bench::Profile* initial=&profile_;
    initial->start_khz=channel_.start_khz;initial->stop_khz=channel_.stop_khz;
    initial->lna=channel_.lna;initial->vga=channel_.vga;initial->threshold=30;
    initial->kind=hunter_bench::ProfileKind::Custom;initial->step_khz=channel_.step_khz;
    start_button.on_select=[this](Button&){measure_live();};
    stop_button.on_select=[this](Button&){disable_live_radio();status.set("STOPPED / NOT LIVE");};
    exit_button.on_select=[&nav](Button&){nav.pop();};
    log_.on_select=[this](Button&){toggle_log();};
    cancel_.on_select=[this](Button&){setup_=false;log_view_=false;refresh();show_recent();start_button.focus();};
    set_.on_select=[this](Button&){
        if(live_running_)return;
        if(setup_){apply();return;}
        setup_=true;draft_=channel_;draft_threshold_=profile_.threshold;draft_kind_=profile_.kind;refresh();
    };
    next_.on_select=[this](Button&){if(setup_){edit_field_=(edit_field_+1u)%8u;refresh();}else show_log();};
    minus_.on_select=[this](Button&){edit(-1);};
    plus_.on_select=[this](Button&){edit(1);};
    save_.on_select=[this](Button&){save_profile();};
    load_.on_select=[this](Button&){load_profile();};
    csv_.on_select=[this](Button&){save_csv();};
    clear_.on_select=[this](Button&){if(!live_running_&&!setup_){history_count_=0;log_index_=0;history_full_=false;note.set("LOG CLEARED");show_log();}};
    refresh();sync_run_button();
}
void M4LabView::sync_run_button(){
    const bool other=setup_||log_view_;
    start_button.hidden(other||live_running_);
    stop_button.hidden(other||!live_running_);
    log_.hidden(other);cancel_.hidden(!other);
    set_.hidden(log_view_);
    plot.hidden(other);
    next_.hidden(!setup_);minus_.hidden(!other);plus_.hidden(!other);
    save_.hidden(!setup_);load_.hidden(!setup_);
    csv_.hidden(!log_view_);clear_.hidden(!log_view_);
    frame_line.set_parent_rect(other?Rect{4,34,232,16}:Rect{4,126,232,16});
    event_.set_parent_rect(other?Rect{4,52,232,16}:Rect{4,143,232,16});
    row2_.set_parent_rect(other?Rect{4,70,232,16}:Rect{4,159,232,16});
    row3_.set_parent_rect(other?Rect{4,88,232,16}:Rect{4,175,232,16});
    row4_.set_parent_rect(other?Rect{4,106,232,16}:Rect{4,191,232,16});
    status.set_parent_rect(other?Rect{4,126,232,16}:Rect{4,207,232,16});
    note.set_parent_rect(other?Rect{4,146,232,16}:Rect{4,224,232,16});
    field_.set_parent_rect(other?Rect{4,176,232,16}:Rect{4,241,232,16});
}
void M4LabView::refresh(){
    char range[]="0000.000..0000.000M";
    neptun_measure::format_range(range,setup_?draft_:channel_);range_.set(std::string_view{range});
    sync_run_button();
    if(log_view_){show_log();return;}
    if(!setup_){show_log_count();return;}
    show_settings();
    const char* name="START kHz";uint32_t value=draft_.start_khz;
    if(edit_field_==1){name="STOP kHz";value=draft_.stop_khz;}
    if(edit_field_==2){name="LNA dB";value=draft_.lna;}
    if(edit_field_==3){name="VGA dB";value=draft_.vga;}
    if(edit_field_==4){name="THR dBFS";value=80u-draft_threshold_;}
    if(edit_field_==5){name="STEP kHz";value=draft_.step_khz;}
    if(edit_field_==6){name="PROFILE";value=uint8_t(draft_kind_);}
    if(edit_field_==7){name="FILE SLOT";value=slot_;}
    char line[28];hunter_bench::Line l(line,sizeof line);
    if(l.literal(name)&&l.add(' ')&&(edit_field_!=4||l.add('-'))&&l.decimal(value)&&l.add(0))field_.set(std::string_view{line});
    sync_run_button();
}
void M4LabView::edit(int d){
    if(live_running_)return;
    if(log_view_){log_index_=hunter_bench::log_position(history_count_,log_index_,d);show_log();return;}
    if(!setup_)return;
    if(edit_field_==0||edit_field_==1)neptun_config::edit_draft(draft_,edit_field_,d);
    if(edit_field_==2||edit_field_==3)neptun_config::edit_draft(draft_,edit_field_,d);
    if(edit_field_==4)draft_threshold_=uint8_t(neptun_config::adjust(draft_threshold_,d,1,1,79));
    if(edit_field_==5)neptun_config::edit_draft(draft_,9,d);
    if(edit_field_==6)draft_kind_=hunter_bench::ProfileKind((uint8_t(draft_kind_)+(d>0?1u:4u))%5u);
    if(edit_field_==7)slot_=d>0?(slot_+1)%10000u:(slot_?slot_-1:9999u);
    refresh();
}
void M4LabView::apply(){
    const hunter_bench::Profile p{draft_.start_khz,draft_.stop_khz,draft_.lna,draft_.vga,draft_threshold_,draft_kind_,draft_.step_khz};
    if(!hunter_bench::valid(p)||!neptun_config::valid_request(draft_)){status.set("INVALID / EDIT");return;}
    profile_=p;channel_=draft_;setup_=false;plot.invalidate();
    recent_count_=0;recent_total_=0;status.set("APPLIED / RF OFF");refresh();show_recent();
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
    if(!plot.trace().collecting()){
        if(!plot.trace().complete()||!plot.trace().begin_pass())return false;
        tile_index_=0;
    }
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
       !plot.configure_trace(grid_)||!grid_.tile(0,tile)){status.set("RANGE ERROR");return;}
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
    ++session_;log_index_=0;recent_count_=0;recent_total_=0;show_recent();
    status.set("RX RUNNING / BENCH");note.set("NOMINAL / UNCAL");sync_run_button();
}
void M4LabView::disable_live_radio(){
    live_running_=false;tile_ready_=false;settling_=false;plot.trace().freeze();recent_count_=0;recent_total_=0;show_recent();sync_run_button();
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
    if(!tune_checked(tile.center_hz)||!plot.trace().accept(tile_index_,bins_,256)){
        disable_live_radio();status.set("CAPTURE INVALID");return;
    }
    recent_count_=0;recent_total_=0;
    if(tile.first==tile.end){show_recent();event_.set("NO OBSERVED BINS");plot.live_changed();++tile_index_;return;}
    bool observed=false;
    const bool valid=hunter_bench::features(bins_,256,tile.first,tile.end,profile_.threshold,
        [&](hunter_bench::Feature f){
            observed=true;
            const auto hz=grid_.bin(tile,f.peak);
            if(hz<0)return false;
            const hunter_bench::Event e{uint64_t(hz)>>11u,tick,f.level,f.last-f.first,f.shape,session_,profile_};
            if(history_count_<32){history_[history_count_++]=e;}else history_full_=true;
            ++recent_total_;if(recent_count_<4)recent_[recent_count_++]=e;
            return true;
        });
    if(!valid){disable_live_radio();status.set("FEATURE INPUT INVALID");return;}
    show_recent();if(!observed)event_.set("NO ABOVE-THRESHOLD BIN");
    show_log_count();if(history_full_)note.set("LOG FULL / EXPORT");
    plot.live_changed();++tile_index_;
}
void M4LabView::show_row(Text& label,const hunter_bench::Event* e){
    char line[29];
    if(e&&hunter_bench::row(*e,line,sizeof line))label.set(std::string_view{line});
    else label.set("");
}
void M4LabView::show_recent(){
    if(setup_||log_view_)return;
    frame_line.set("MHz SHAPE dBFS QUALITY");
    show_row(event_,recent_count_>0?&recent_[0]:nullptr);
    show_row(row2_,recent_count_>1?&recent_[1]:nullptr);
    show_row(row3_,recent_count_>2?&recent_[2]:nullptr);
    show_row(row4_,recent_count_>3?&recent_[3]:nullptr);
    if(!recent_count_)event_.set("NO OBSERVATION");
}
void M4LabView::show_log_count(){
    char line[29];hunter_bench::Line l(line,sizeof line);
    if(l.literal("LOG ")&&l.decimal(history_count_)&&l.literal("/32 TILE ")&&
       l.decimal(recent_total_)&&l.add(0))field_.set(std::string_view{line});
}
void M4LabView::toggle_log(){
    if(live_running_||setup_)return;
    log_view_=true;log_index_=hunter_bench::log_position(history_count_,log_index_,0);
    refresh();minus_.focus();
}
void M4LabView::show_log(){
    if(!log_view_||live_running_)return;
    frame_line.set("LOG MHz SHAPE dBFS");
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
void M4LabView::show_settings(){
    frame_line.set("SET / EDIT DRAFT");
    char a[29];hunter_bench::Line l(a,sizeof a);
    if(l.literal("START ")&&l.decimal(draft_.start_khz)&&l.literal(" kHz")&&l.add(0))event_.set(std::string_view{a});
    hunter_bench::Line b(a,sizeof a);
    if(b.literal("STOP  ")&&b.decimal(draft_.stop_khz)&&b.literal(" kHz")&&b.add(0))row2_.set(std::string_view{a});
    hunter_bench::Line c(a,sizeof a);
    if(c.literal("LNA ")&&c.decimal(draft_.lna)&&c.literal(" VGA ")&&c.decimal(draft_.vga)&&c.literal(" dB")&&c.add(0))row3_.set(std::string_view{a});
    hunter_bench::Line d(a,sizeof a);
    if(d.literal("THR -")&&d.decimal(80u-draft_threshold_)&&d.literal(" STEP ")&&d.decimal(draft_.step_khz)&&d.add(0))row4_.set(std::string_view{a});
    hunter_bench::Line e(a,sizeof a);
    if(e.literal(hunter_bench::profile_name(draft_kind_))&&e.literal(" SLOT ")&&e.decimal(slot_)&&e.add(0))note.set(std::string_view{a});
    status.set("SET: APPLY / BACK:CANCEL");
}
bool M4LabView::make_dir(){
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
    if(setup_){apply();if(setup_)return;}
    uint8_t bytes[hunter_bench::profile_bytes];
    if(!hunter_bench::encode(profile_,bytes,sizeof bytes)||!make_dir()){status.set("PROFILE / SD ERROR");return;}
    char16_t path[]=u"/NEPTUN/HUNTER/P___0000.nhp";
    profile_path(path);
    
    if(f_open(&io_file_,reinterpret_cast<const TCHAR*>(path),FA_WRITE|FA_CREATE_NEW)!=FR_OK){status.set("SLOT EXISTS / SD ERROR");return;}
    UINT written=0;const bool ok=f_write(&io_file_,bytes,sizeof bytes,&written)==FR_OK&&written==sizeof bytes;
    const bool synced=f_sync(&io_file_)==FR_OK,closed=f_close(&io_file_)==FR_OK;
    status.set(ok&&synced&&closed?"PROFILE SAVED":"PROFILE INCOMPLETE");
}
void M4LabView::load_profile(){
    if(live_running_||log_view_)return;
    char16_t path[]=u"/NEPTUN/HUNTER/P___0000.nhp";
    profile_path(path);
    if(f_open(&io_file_,reinterpret_cast<const TCHAR*>(path),FA_READ)!=FR_OK){status.set("PROFILE OPEN ERROR");return;}
    uint8_t bytes[hunter_bench::profile_bytes];UINT read=0;
    const bool ok=f_size(&io_file_)==sizeof bytes&&f_read(&io_file_,bytes,sizeof bytes,&read)==FR_OK&&read==sizeof bytes;
    const bool closed=f_close(&io_file_)==FR_OK;hunter_bench::Profile p{};
    if(!ok||!closed||!hunter_bench::decode(bytes,sizeof bytes,p)){status.set("PROFILE INVALID");return;}
    draft_=channel_;draft_.start_khz=p.start_khz;draft_.stop_khz=p.stop_khz;draft_.lna=p.lna;draft_.vga=p.vga;
    draft_threshold_=p.threshold;draft_kind_=p.kind;draft_.step_khz=p.step_khz;apply();status.set("PROFILE LOADED");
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
    const char* head="frequency_hz,m4_tick,dbfs,width_bins,shape,class,coverage,session,start_khz,stop_khz,lna_db,vga_db,threshold_dbfs,profile_kind,step_khz\n";
    unsigned n=0;while(head[n])++n;
    bool ok=sink(head,n);
    for(unsigned i=0;i<history_count_&&ok;++i)ok=hunter_bench::csv_row(history_[i],sink);
    const bool synced=f_sync(&io_file_)==FR_OK,closed=f_close(&io_file_)==FR_OK;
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
    if(!live_running_)return;
    if(!tile_ready_){
        if(!prepare_tile()){disable_live_radio();status.set("RX PLAN / TUNE ERROR");}
        return;
    }
    if(settling_&&chTimeNow()-last_<MS2ST(20))return;
    capture_live();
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
