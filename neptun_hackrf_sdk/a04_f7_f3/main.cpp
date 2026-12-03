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
#include "profile_reader.hpp"
#include "snapshot.hpp"
#include "channel_config.hpp"
#include "config_wire.hpp"
#include "measurement.hpp"
#include "calibration.hpp"
#include "measurement_export.hpp"
#include "spectrum_module.hpp"
#include "stream_export.hpp"
// Actual live receiver states; historical P06 lab remains in its original source.
enum class LabState { Cold, Live, Error, Stopped };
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
    static constexpr unsigned live_width=205; // 232px module, 26px axis, 1px border
    neptun_module::Trace& trace(){return trace_;}
    bool configure_trace(const neptun_module::Grid& g){
        return trace_.configure(g,columns_,live_width)&&trace_.begin_pass();
    }
    void live_changed(){set_dirty();}
    void configure_live(const neptun_profile::Profile& profile){
        configure(profile,0);count_=1;page_=0;selected_=0;detail_=true;live_data_=true;set_parent_rect({4,0,232,244});set_dirty();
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
    void clear(){
        trace_.freeze();
        for(auto& c:columns_)c.valid=false;
        for(auto& c:slots_){c.valid=false;c.old=false;}
        set_dirty();
    }
    void paint_live(Painter& p,const Rect& r){
        const int ox=r.left(),oy=r.top();
        const int x=ox+26,top=oy+34,h=r.height()-36;
        if(r.width()!=232||h<16)return;
        p.fill_rectangle(r,Color::black());
        const Style grey{style().font,Color::black(),Color::grey()};
        const Style yellow{style().font,Color::black(),Color::yellow()};
        char range[]="0000.000..0000.000M";
        neptun_measure::format_range(range,channel_);
        p.draw_string(Point{ox+1,oy},yellow,std::string_view{range});
        neptun_module::Peak peak{};
        const bool found=trace_.peak(peak);
        if(found){
            char pk[]="PK 0000.000M -00dBFS";
            neptun_measure::format_full_peak(marker_khz((uint64_t(peak.sample.frequency)+1024u)>>11u),peak.sample.level,pk);
            p.draw_string(Point{ox+1,oy+16},yellow,std::string_view{pk});
        }else p.draw_string(Point{ox+1,oy+16},yellow,"NO CURRENT DATA");
        p.draw_string(Point{ox+184,oy},grey,neptun_config::wide(channel_)?"SWP":"RX");
        p.draw_rectangle(Rect{x-1,top-1,207,h+2},Color::grey());
        const unsigned depth=channel_.depth;
        for(unsigned j=0;j<=4;++j){
            const unsigned db=j*depth/4u;
            char tick[4];tick[0]=j?'-':' ';tick[1]=char('0'+db/10u);tick[2]=char('0'+db%10u);tick[3]=0;
            const int gy=top+int(j*unsigned(h-1)/4u);
            int ty=gy-7;if(ty<top)ty=top;if(ty>top+h-16)ty=top+h-16;
            p.draw_string(Point{ox,ty},grey,std::string_view{tick});
            if(j&&j<4){
                p.draw_hline(Point{x,gy},live_width,Color::grey());
                p.draw_vline(Point{x+int(j*(live_width-1)/4u),top},h,Color::grey());
            }
        }
        int py=0;bool prior=false;
        for(unsigned k=0;k<live_width;++k){
            const auto& c=columns_[k];
            if(!c.valid){prior=false;continue;}
            const unsigned db=80u-c.level;
            const int y=top+int((db>depth?depth:db)*unsigned(h-1)/depth);
            const int lo=prior&&py<y?py:y,hi=prior&&py>y?py:y;
            p.draw_vline(Point{x+int(k),lo},hi-lo+1,Color::cyan());
            py=y;prior=true;
        }
        if(found){
            const unsigned db=80u-peak.sample.level;
            const int y=top+int((db>depth?depth:db)*unsigned(h-1)/depth);
            const int mt=y>top+6?y-6:top;
            p.draw_vline(Point{x+int(peak.column),mt},6,Color::yellow());
        }
    }
    void paint(Painter& p) override {
        const auto r=screen_rect();const int ox=r.left(),oy=r.top();
        if(live_data_){paint_live(p,r);return;}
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
            if(profile_->count)neptun_profile::display_name(profile_->bands[index].name,name,sizeof name);
            else {name[0]='D';name[1]='E';name[2]='M';name[3]='O';name[4]=' ';name[5]=char('A'+index);}
            const auto& c=slots_[index];
            p.draw_string(Point{ox+1,oy+y},label,std::string_view{name});
            p.draw_string(Point{ox+184,oy+y},c.valid&&!c.old?label:stale,c.valid?(file_data_?"FILE":(c.old?"OLD":"SYN")):"---");
            const int top=y+16,h=detail_?106:row_h-18;
            if(detail_&&file_data_){
                // A step trace does not invent intermediate bins.
                p.draw_rectangle(Rect{ox+32,oy+top,200,h},Color::grey());
                p.draw_string(Point{ox+1,oy+top},label,"0");
                const unsigned depth=80u;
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
                    const int x=33+int(k*197u/127u);
                    if(c.bars[k]>80u){prior=false;continue;}
                    const unsigned db=80u-c.bars[k];
                    const int v=top+1+int((db>depth?depth:db)*103u/depth);
                    if(prior){
                        if(x>px)p.draw_hline(Point{ox+px,oy+py},x-px,Color::cyan());
                        const int lo=py<v?py:v,hi=py>v?py:v;
                        p.draw_vline(Point{ox+x,oy+lo},hi-lo+1,Color::cyan());
                    }else p.draw_vline(Point{ox+x,oy+v},1,Color::cyan());
                    px=x;py=v;prior=true;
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
            if(detail_&&file_data_){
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
    neptun_module::Trace trace_{};
    neptun_module::Column columns_[live_width]{};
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
    ~M4LabView() override {shutdown_owned();}
    std::string title() const override {return "A04-F7-F3";}
    void focus() override {if(offline_)detail_button.focus();else if(preview_)start_button.focus();else load_.focus();}
private:
    LabState state_{LabState::Cold};
    bool owned_{false};
    uint32_t seq_{0},gaps_{0};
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
    neptun_module::Grid grid_{};
    uint64_t tile_index_{0};
    bool tile_ready_{false},settling_{false};
    FIL record_file_{};
    bool record_open_{false};
    neptun_export::StreamCapture recording_{};
    bool close_record();
    bool prepare_grid();
    bool prepare_tile();
    void sync_run_button();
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
    Text setup_row{{4,36,232,16},"START"};
    Text setup_value{{4,56,232,16},"---"};
    Text setup_range{{4,76,232,16},"---"};
    Text setup_info{{4,96,232,16},"20 MS/s FFT256"};
    Text setup_result{{4,116,232,16},""};
    Button setup_step{{4,136,232,22},"STEP"};
    Button setup_next{{4,160,232,26},"NEXT"};
    Button setup_minus{{4,190,112,30},"-"};
    Button setup_plus{{124,190,112,30},"+"};
    Button setup_done{{4,234,112,26},"APPLY"};
    Button setup_cancel{{4,264,232,26},"CANCEL"};
    Button setup_save{{124,234,112,26},"CSV"};
    Button setup_button{{82,278,72,26},"SET"};
    const char* live_block_reason() const;
    void measure_live();
    void stop_live();
    SpectrumPlot plot{};
    Text preview_header{{4,0,232,16},"SPECTRUM"};
    Text frame_line{{4,16,232,16},"NO FRAME"};
    Button page_button{{4,264,112,26},"PAGE"};
    Button detail_button{{4,234,112,26},"DETAIL"};
    Button next_detail_button{{124,234,112,26},"NEXT"};
    void load_snapshot();
    void enter_preview();
    void visibility();
    bool channel_empty() const;
    void show_frame(uint32_t fft_ticks);
    uint32_t last_{0};
    void start();
    void stop();
    void sample();
    void render(Text& t,uint32_t n);
    void shutdown_owned();
    Text status{{4,200,232,16},"RF OFF"};
    Text note{{4,216,232,16},"START / EXIT"};
    Button start_button{{4,278,72,26},"START"};
    Button stop_button{{4,278,72,26},"STOP"};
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
        char line[30];axis_hz(line,hz,prefix);t.set(std::string_view{line});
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
    add_children({&preview_header,&frame_line,&plot,&status,&note,&start_button,&stop_button,&page_button,&exit_button,&detail_button,&next_detail_button,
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
    show_slot();visibility();
    start_button.on_select=[this](Button&){start();};
    stop_button.on_select=[this](Button&){stop();};
    exit_button.on_select=[this,&nav](Button&){if(state_!=LabState::Error)nav.pop();};
}
void M4LabView::visibility(){
    const bool config=!preview_;
    mode_.hidden(!config);slot_text_.hidden(!config);profile_name_.hidden(!config);band_name_.hidden(!config);
    start_text_.hidden(!config);stop_text_.hidden(!config);status_.hidden(!config);
    prev_.hidden(!config);next_.hidden(!config);load_.hidden(!config);prev_band_.hidden(!config);
    next_band_.hidden(!config);dsp_.hidden(!config);data_.hidden(!config);exit_.hidden(!config);
    preview_header.hidden(config||live_mode_);frame_line.hidden(config||live_mode_);plot.hidden(config);
    status.hidden(config);note.hidden(config);sync_run_button();
    detail_button.hidden(config||!offline_);next_detail_button.hidden(config||!offline_);
    page_button.hidden(config||live_mode_);exit_button.hidden(config);
    setup_button.hidden(config||!live_mode_||setup_);
    setup_title.hidden(!setup_);setup_row.hidden(!setup_);setup_value.hidden(!setup_);
    setup_range.hidden(!setup_);setup_info.hidden(!setup_);setup_result.hidden(!setup_);setup_next.hidden(!setup_);
    setup_step.hidden(!setup_);setup_cancel.hidden(!setup_);
    setup_minus.hidden(!setup_);setup_plus.hidden(!setup_);setup_done.hidden(!setup_);setup_save.hidden(!setup_);
    if(setup_){
        preview_header.hidden(true);frame_line.hidden(false);plot.hidden(true);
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
    visibility();detail_button.focus();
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
    status.set_parent_rect({4,244,232,16});note.set_parent_rect({4,260,232,16});exit_button.set_parent_rect({164,278,72,26});
    show_hz(preview_header,neptun_config::center(channel_),"NOM CF");
    frame_line.set("RELATIVE POWER dBFS");
    status.set("BENCH / RF OFF");note.set("START / EXIT");
    visibility();start_button.focus();
}
void M4LabView::sync_run_button(){
    const bool hide=!preview_||offline_||setup_;
    start_button.hidden(hide||live_running_);
    stop_button.hidden(hide||!live_running_);
}
bool M4LabView::close_record(){
    if(!record_open_)return true;
    record_open_=false;
    const auto synced=f_sync(&record_file_);
    const auto closed=f_close(&record_file_);
    return synced==FR_OK&&closed==FR_OK;
}
bool M4LabView::prepare_grid(){
    const bool wide=neptun_config::wide(channel_);
    if(!grid_.configure(int64_t(channel_.start_khz)*1000,int64_t(channel_.stop_khz)*1000,
        int64_t(neptun_config::max_khz)*1000,live_fs,neptun_config::fft_size(channel_),wide?10000000u:live_fs))return false;
    tile_index_=0;tile_ready_=false;settling_=false;
    return plot.configure_trace(grid_);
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
    last_=chTimeNow();tile_ready_=true;
    return true;
}
bool M4LabView::tune_checked(int64_t center){
    // ReceiverModel is the sole RF tuning owner. This is model readback only.
    auto& rx=portapack::receiver_model;
    if(rx.target_frequency()!=center||rx.sampling_rate()!=live_fs)return false;
    applied_rate_=rx.sampling_rate();
    return true;
}
void M4LabView::measure_live(){
    if(live_running_||setup_||state_==LabState::Error||!neptun_config::valid_request(channel_))return;
    if(const auto* why=live_block_reason()){
        status.set(why);note.set("RF OFF / EXIT");return;
    }
    captured_valid_=false;plot.clear();
    const bool wide=neptun_config::wide(channel_);
    neptun_module::Tile first_tile{};
    if((wide&&reference_.enabled)||!prepare_grid()||!grid_.tile(0,first_tile)){
        status.set("RANGE SETUP ERROR");note.set("REF OFF / RETRY");return;
    }
    if(record_open_){
        auto sink=[this](const char* data,unsigned size){
            UINT written=0;return f_write(&record_file_,data,size,&written)==FR_OK&&written==size;
        };
        if(!recording_.begin(sink,grid_,channel_)){close_record();status.set("CSV HEADER ERROR");return;}
    }
    auto& rx=portapack::receiver_model;
    saved_rate_=rx.sampling_rate();
    saved_bandwidth_=rx.baseband_bandwidth();
    saved_mode_=rx.modulation();
    saved_lna_=rx.lna();saved_vga_=rx.vga();
    saved_amp_=rx.rf_amp();saved_center_=rx.target_frequency();
    const auto center=first_tile.center_hz;
    rx.set_target_frequency(center);
    if(rx.target_frequency()!=center){
        rx.set_target_frequency(saved_center_);
        status.set("RX TUNE SET ERROR");note.set("RF OFF / EXIT");return;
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
        disable_live_radio();status.set("RX MODEL ERROR");note.set("RF OFF / START");return;
    }
    live_running_=true;state_=LabState::Live;tile_ready_=true;settling_=true;
    status.set(record_open_?"CSV CAPTURE / RX":"RX RUNNING");note.set("NOMINAL / UNCAL");
    last_=chTimeNow();sync_run_button();stop_button.focus();
}
void M4LabView::disable_live_radio(){
    live_running_=false;tile_ready_=false;settling_=false;plot.trace().freeze();sync_run_button();
    if(!rx_enabled_){close_record();return;}
    auto& rx=portapack::receiver_model;
    rx.disable();rx_enabled_=false;
    rx.set_target_frequency(saved_center_);
    rx.set_modulation(saved_mode_);rx.set_sampling_rate(saved_rate_);
    rx.set_baseband_bandwidth(saved_bandwidth_);rx.set_rf_amp(saved_amp_);
    rx.set_lna(saved_lna_);rx.set_vga(saved_vga_);
    close_record();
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
    neptun_module::Tile tile{};
    if(!tile_ready_||!grid_.tile(tile_index_,tile)||!tune_checked(tile.center_hz)){
        disable_live_radio();state_=LabState::Stopped;status.set("RX PLAN / MODEL ERROR");return;
    }
    tile_ready_=false;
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
    if(complete&&!tune_checked(tile.center_hz))complete=false;
    if(complete&&!plot.trace().accept(tile_index_,captured_bins_,n))complete=false;
    if(complete){
        plot.live_changed();
        if(record_open_){
            auto sink=[this](const char* data,unsigned size){
                UINT written=0;return f_write(&record_file_,data,size,&written)==FR_OK&&written==size;
            };
            if(!recording_.append(sink,tile_index_,captured_bins_,n,first,live_request_,captured_.tick)){
                disable_live_radio();state_=LabState::Stopped;status.set("CSV WRITE ERROR");note.set("INCOMPLETE / RF OFF");return;
            }
            if(plot.trace().complete()){
                const bool ended=recording_.finish(sink);
                const bool closed=close_record();
                disable_live_radio();state_=LabState::Stopped;
                if(seq_!=UINT32_MAX)++seq_;
                show_frame(captured_.fft_ticks);
                status.set(ended&&closed?"CSV COMPLETE / RF OFF":"CSV INCOMPLETE");
                note.set("START / SET / EXIT");start_button.focus();return;
            }
        }
        ++tile_index_;
        if(wide){
            if(plot.trace().complete()){
                captured_config_=channel_;captured_valid_=true;
                if(seq_!=UINT32_MAX)++seq_;
                show_frame(captured_.fft_ticks);
            }
            status.set(record_open_?"CSV CAPTURE / RX":plot.trace().complete()?"SWEEP / NOMINAL":"SWEEP / MIXED AGE");
            note.set("NOMINAL / UNCAL");return;
        }
    }
    if(complete){
        unsigned peak=0;uint8_t level=0;
        for(unsigned i=0;i<n;++i)
            if(neptun_config::bin_included(channel_,i)&&captured_bins_[i]>level){peak=i;level=captured_bins_[i];}
        captured_config_=channel_;captured_valid_=true;
        captured_diag_.ref=reference_;captured_diag_.seq=captured_.seq;
        captured_diag_.rate=applied_rate_;captured_diag_.model_ok=true;
        captured_diag_.peak_hz=level?neptun_config::bin_hz(channel_,peak):0;
        captured_diag_.dbfs=int16_t(int(level)-80);captured_diag_.peak_valid=level!=0;
        if(seq_!=UINT32_MAX)++seq_;
        show_frame(captured_.fft_ticks);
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
    disable_live_radio();plot.clear();frame_line.set("NO VALID FRAME");
    state_=LabState::Stopped;note.set("RF OFF / START");
    if(result==neptun_rx_result::Status::NoData)status.set("RX NO DATA");
    else if(result==neptun_rx_result::Status::DmaError)status.set("RX DMA ERROR");
    else status.set("RX FRAME INVALID");
}
void M4LabView::stop_live(){
    if(state_==LabState::Error)return;
    const bool recording=record_open_;
    disable_live_radio();state_=LabState::Stopped;
    status.set("PAUSED / RF OFF");
    note.set(recording?"CSV INCOMPLETE":"START / SET / EXIT");
    start_button.focus();
}

void M4LabView::setup_open(){
    if(!live_mode_||state_==LabState::Error)return;
    stop_live();if(live_running_)return;
    draft_=channel_;draft_ref_=reference_;setup_=true;edit_field_=0;
    setup_row.set_style(Theme::getInstance()->fg_cyan);
    setup_value.set_style(Theme::getInstance()->fg_yellow);
    setup_range.set_style(Theme::getInstance()->fg_cyan);
    setup_result.set(neptun_config::wide(channel_)?"CSV: NEW FULL SWEEP":"EDIT / APPLY / SAVE");
    setup_refresh();visibility();setup_next.focus();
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
    else setup_result.set("APPLY TO USE");
    setup_refresh();
}
void M4LabView::setup_close(){
    if(!setup_)return;
    if(!neptun_config::valid_request(draft_)){
        if(draft_.stop_khz<=draft_.start_khz)setup_result.set("SET STOP > START");
        else setup_result.set("INVALID SETTINGS");
        return;
    }
    if(draft_ref_.enabled&&neptun_config::wide(draft_)){setup_result.set("REF REQUIRES NARROW");return;}
    if(draft_ref_.enabled&&!neptun_cal::valid(draft_ref_,draft_)){setup_result.set("REF OUTSIDE RANGE");return;}
    const bool changed=!neptun_config::same_settings(channel_,draft_)||!neptun_cal::same(reference_,draft_ref_);
    channel_=draft_;reference_=draft_ref_;
    if(changed){captured_valid_=false;plot.set_channel(channel_);}
    setup_=false;show_hz(preview_header,neptun_config::center(channel_),"CF ");
    if(!captured_valid_)frame_line.set("NO CURRENT FRAME");
    visibility();start_button.focus();
}
void M4LabView::cancel_setup(){
    if(!setup_)return;
    draft_=channel_;draft_ref_=reference_;setup_=false;
    visibility();start_button.focus();
}
__attribute__((noipa)) void M4LabView::save_measurement(){
    if(setup_&&(!neptun_config::same_settings(channel_,draft_)||!neptun_cal::same(reference_,draft_ref_))){
        setup_result.set("APPLY / START FIRST");return;
    }
    const bool wide=neptun_config::wide(channel_);
    if(!setup_||live_running_||(!wide&&!captured_valid_)||(owned_&&!live_quiet_)||!neptun_config::valid_request(channel_)){
        setup_result.set("NO CURRENT FRAME");return;
    }
    // Explicit operator SAVE only. FA_CREATE_NEW never truncates an existing path.
    const auto parent=f_mkdir(reinterpret_cast<const TCHAR*>(u"/NEPTUN"));
    if(parent!=FR_OK&&parent!=FR_EXIST){setup_result.set("SD DIR ERROR");return;}
    const auto dir=f_mkdir(reinterpret_cast<const TCHAR*>(u"/NEPTUN/MEASUREMENTS"));
    if(dir!=FR_OK&&dir!=FR_EXIST){setup_result.set("SD DIR ERROR");return;}
    char16_t filename[]=u"/NEPTUN/MEASUREMENTS/F7_0000.csv";
    FRESULT rc=FR_EXIST;
    // Bounded collision search; every open is exclusive.
    for(unsigned attempt=0;attempt<128&&file_no_<10000u;++attempt,++file_no_){
        unsigned n=file_no_;
        for(int i=27;i>=24;--i){filename[i]=char16_t(u'0'+n%10u);n/=10u;}
        rc=f_open(&record_file_,reinterpret_cast<const TCHAR*>(filename),FA_WRITE|FA_CREATE_NEW);
        if(rc!=FR_EXIST)break;
    }
    if(rc!=FR_OK){setup_result.set(rc==FR_EXIST?"NAME LIMIT / RETRY":"SD OPEN ERROR");return;}
    ++file_no_;record_open_=true;
    if(wide){
        setup_=false;visibility();measure_live();
        if(!live_running_){close_record();setup_=true;visibility();setup_result.set("CSV START ERROR");}
        return;
    }
    auto sink=[this](const char* data,unsigned size){
        UINT written=0;return f_write(&record_file_,data,size,&written)==FR_OK&&written==size;
    };
    const bool complete=neptun_export::encode(sink,captured_config_,captured_,captured_bins_,&captured_diag_,&calibration_);
    const bool closed=close_record();
    if(!complete||!closed){setup_result.set("CSV INCOMPLETE");return;}
    char label[]="SAVED F7_0000.csv";
    for(unsigned i=0;i<4;++i)label[9+i]=char(filename[24+i]);
    setup_result.set(std::string_view{label});
}

void M4LabView::render(Text& t,uint32_t n){
    if(n>999999)n=999999;
    char d[6];for(int i=5;i>=0;--i){d[i]=static_cast<char>('0'+n%10);n/=10;}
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
// In F7 the only preview entry paths are FILE and LIVE RX. The old
// synthetic/telemetry lab is preserved in its qualified historical app.
void M4LabView::start(){if(live_mode_&&!offline_)measure_live();}
void M4LabView::stop(){if(live_mode_&&!offline_)stop_live();}
void M4LabView::sample(){
    if(!preview_||offline_||!live_mode_)return;
    if(!live_running_)return;
    if(!tile_ready_){
        if(!prepare_tile()){disable_live_radio();state_=LabState::Stopped;status.set("RX PLAN / TUNE ERROR");}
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
    CURRENT_HEADER_VERSION,VERSION_MD5,"NEPTUN F7 F3",
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v,app_location_t::UTILITIES,-1,{'N','M','E','2'},0
};
}
