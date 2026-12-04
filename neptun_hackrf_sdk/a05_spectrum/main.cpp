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
#include "channel_config.hpp"
#include "config_wire.hpp"
#include "measurement.hpp"
#include "calibration.hpp"
#include "measurement_export.hpp"
#include "neptun_core/trace_tools.hpp"
#include "neptun_core/frequency_range.hpp"
#include "spectrum_controls.hpp"
#include "keypad_entry.hpp"
#include "settings_codec.hpp"
#include "plot_columns.hpp"
#include "stream_export.hpp"
// Actual live receiver states; historical P06 lab remains in its original source.
enum class LabState { Cold, Live, Error, Stopped };
// One shared literal-to-view conversion rather than repeated call-site code.
static __attribute__((noipa)) void text_literal(Text& t,const char* s){
    t.set(std::string_view{s});
}
static __attribute__((noipa)) void draw_literal(Painter& p,Point pt,const Style& style,const char* s){
    p.draw_string(pt,style,std::string_view{s});
}
static __attribute__((noipa)) void draw_h(Painter& p,int x,int y,int w,Color c){
    p.draw_hline(Point{x,y},w,c);
}
// All export paths share the exact same sink type and write contract.
struct FileSink {
    FIL* file;
    __attribute__((noipa)) bool operator()(const char* data,unsigned size){
        UINT written=0;
        return f_write(file,data,size,&written)==FR_OK&&written==size;
    }
};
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
    SpectrumPlot(){set_parent_rect({4,0,232,244});set_focusable(true);}
    void set_channel(const neptun_config::Channel& c){channel_=c;clear();}
    static constexpr unsigned live_width=205; // 232px module, 26px axis, 1px border
    neptun_module::Trace& trace(){return trace_;}
    bool configure_trace(const neptun_module::Grid& g){
        return trace_.configure(g,columns_,live_width)&&trace_.begin_pass();
    }
    void live_changed(){set_dirty();}
    void on_show() override {render_valid_=false;}
    void on_focus() override {set_dirty();}
    void on_blur() override {set_dirty();}
    void invalidate(){render_valid_=false;set_dirty();}
    void keypad_begin(int64_t hz,bool db=false){
        keypad_db_=db;
        entry_.prefill(hz);key_index_=0;touch_key_=15;keypad_=true;set_focusable(true);set_dirty();
    }
    void keypad_end(){keypad_=false;set_dirty();}
    bool keypad_active() const{return keypad_;}
    unsigned keypad_action() const{return entry_.action;}
    int64_t keypad_hz() const{return entry_.hz();}
    unsigned quick_id() const{return neptun_a05::quick_field_at(quick_index_);}
    int take_delta(){const int d=quick_delta_;quick_delta_=0;return d;}
    bool take_edit(){const bool v=quick_edit_;quick_edit_=false;return v;}
    void clear_quick(){quick_delta_=0;quick_edit_=false;}
    void set_quick_channel(const neptun_config::Channel& c){channel_=c;set_dirty();}
    bool on_touch(const TouchEvent e) override {
        if(!keypad_){
            const auto r=screen_rect();
            const int x=e.point.x()-r.left(),y=e.point.y()-r.top();
            if(e.type==TouchEvent::Type::Start){
                quick_touch_=10;
                if(x>=0&&x<232&&y>=0&&y<32)quick_touch_=unsigned(y/16*2+x/116);
                else if(y>=228&&y<244)quick_touch_=quick_index_>=4?quick_index_:4;
                if(quick_touch_<10){clear_quick();quick_index_=quick_touch_;focus();set_dirty();return true;}
                return false;
            }
            if(e.type==TouchEvent::Type::End&&quick_touch_<10){
                if(x>=0&&x<232&&((quick_touch_<4&&y>=0&&y<32&&unsigned(y/16*2+x/116)==quick_touch_)||
                    (quick_touch_>=4&&y>=228&&y<244)))quick_edit_=true;
                quick_touch_=10;return true;
            }
            return quick_touch_<10;
        }
        const auto r=screen_rect();
        const unsigned key=neptun_a05::KeypadEntry::hit(e.point.x()-r.left(),e.point.y()-r.top());
        if(e.type==TouchEvent::Type::Start){
            touch_key_=key;
            if(key<15){key_index_=key;set_dirty();}
        }else if(e.type==TouchEvent::Type::End){
            if(key<15&&key==touch_key_){key_index_=key;entry_.key(key);set_dirty();}
            touch_key_=15;
        }
        return true;
    }
    bool on_key(const KeyEvent e) override {
        if(!keypad_){
            if(e==KeyEvent::Select){quick_edit_=true;return true;}
            if(e==KeyEvent::Left||e==KeyEvent::Right){
                clear_quick();quick_index_=(quick_index_+(e==KeyEvent::Left?9u:1u))%10u;
                set_dirty();return true;
            }
            return false;
        }
        if(e==KeyEvent::Select)entry_.key(key_index_);
        else if(e==KeyEvent::Back)entry_.key(14);
        else if(e==KeyEvent::Left)key_index_=(key_index_+14)%15;
        else if(e==KeyEvent::Right)key_index_=(key_index_+1)%15;
        else if(e==KeyEvent::Up)key_index_=(key_index_+12)%15;
        else if(e==KeyEvent::Down)key_index_=(key_index_+3)%15;
        else return false;
        set_dirty();return true;
    }
    bool on_encoder(const EncoderEvent e) override {
        if(!keypad_){
            const int d=e>32?32:e< -32?-32:int(e);
            quick_delta_+=d;
            if(quick_delta_>32)quick_delta_=32;else if(quick_delta_< -32)quick_delta_=-32;
            return true;
        }
        key_index_=unsigned((int(key_index_)+e%15+15)%15);set_dirty();return true;
    }
    void paint_keypad(Painter& p,const Rect& r){
        render_valid_=false;
        const int x=r.left(),y=r.top();
        p.fill_rectangle(r,Color::black());
        const Style yellow{style().font,Color::black(),Color::yellow()};
        const Style grey{style().font,Color::black(),Color::grey()};
        draw_literal(p,Point{x+4,y},yellow,keypad_db_?"NEW VALUE dB":"NEW VALUE MHz");
        p.draw_string(Point{x+4,y+16},yellow,entry_.length?std::string_view{entry_.chars,entry_.length}:std::string_view{"_"});
        draw_literal(p,Point{x+4,y+32},grey,entry_.error?"INVALID / CLR OR <":"TOUCH / SELECT");
        draw_h(p,x,y+198,231,Color::grey());
        const auto& font=style().font;
        for(unsigned i=0;i<15;++i){
            const int bx=x+int(i%3)*77,by=y+48+int(i/3)*38;
            const bool selected=i==key_index_;
            const Color bg=selected?Color::yellow():i==12?Color::dark_orange():i==13?Color::dark_green():i==14?Color::dark_red():Color::dark_grey();
            const Color fg=selected?Color::black():Color::white();
            const Style key_style{font,bg,fg};
            p.fill_rectangle(Rect{bx,by,76,34},bg);
            char digit=char('1'+i);if(i==9)digit='.';else if(i==10)digit='0';else if(i==11)digit='<';
            const std::string_view label=i<12?std::string_view{&digit,1}:std::string_view{i==12?"CLR":i==13?"OK":"CANCEL"};
            const int tx=bx+(76-int(label.size())*font.char_width())/2;
            const int ty=by+(34-font.line_height())/2;
            p.draw_string(Point{tx,ty},key_style,label);
        }
    }
    void set_markers(const neptun_a05::Markers& v){markers_=v;set_dirty();}
    void clear(){
        trace_.freeze();
        for(auto& c:columns_)c.valid=false;
        set_dirty();
    }
    __attribute__((noipa)) void cached_line(Painter& p,unsigned slot,int x,int y,int w,const Style& st,std::string_view value,bool full){
        unsigned n=unsigned(w/st.font.char_width());
        if(n>29)n=29;
        char line[29];bool changed=full||text_bg_[slot]!=st.background.v||text_fg_[slot]!=st.foreground.v;
        for(unsigned i=0;i<n;++i){
            line[i]=i<value.size()?value[i]:' ';
            if(line[i]!=text_cache_[slot][i])changed=true;
            text_cache_[slot][i]=line[i];
        }
        if(!changed)return;
        text_bg_[slot]=st.background.v;text_fg_[slot]=st.foreground.v;
        p.draw_string(Point{x,y},st,std::string_view{line,n});
    }
    __attribute__((noipa)) void quick_text(Painter& p,int x,int y,unsigned ordinal,bool full){
        const unsigned id=neptun_a05::quick_field_at(ordinal);
        const char* name=id==0?"ST ":id==1?"SP ":id==8?"CF ":id==15?"BW ":id==9?"STEP ":id==2?"LNA ":id==3?"VGA ":id==7?"SCALE ":id==17?"M1 ":"M2 ";
        neptun_a05::KeypadEntry value;value.prefill(neptun_a05::quick_value(channel_,markers_,id));
        char line[29];unsigned n=0;
        while(*name)line[n++]=*name++;
        for(unsigned i=0;i<value.length;++i)line[n++]=value.chars[i];
        const bool selected=ordinal==quick_index_&&has_focus();
        const Style st{style().font,selected?Color::dark_cyan():Color::black(),selected?Color::white():Color::cyan()};
        const int w=ordinal<4?116:232;
        cached_line(p,ordinal<4?ordinal:4,x,y,w,st,std::string_view{line,n},full);
    }
    void paint_live(Painter& p,const Rect& r){
        const int ox=r.left(),oy=r.top();
        const int x=ox+26,top=oy+(markers_.mode>=2?66:50),h=r.height()-(top-oy)-18;
        if(r.width()!=232||h<16||h>int(neptun_a05::plot_max_height))return;
        const unsigned depth=channel_.depth;
        const bool full=!render_valid_||last_top_!=top||last_x_!=x||last_h_!=h||last_depth_!=depth||(parent()&&parent()->dirty());
        if(full)p.fill_rectangle(r,Color::black());
        const Style grey{style().font,Color::black(),Color::grey()};
        const Style yellow{style().font,Color::black(),Color::yellow()};
        for(unsigned i=0;i<4;++i)quick_text(p,ox+int(i%2)*116,oy+int(i/2)*16,i,full);
        quick_text(p,ox,oy+228,quick_index_>=4?quick_index_:4,full);
        neptun_module::Peak peak{};
        const auto valid_marker=[&](int64_t hz,neptun_module::Peak& out){
            return hz>=int64_t(channel_.start_khz)*1000&&hz<int64_t(channel_.stop_khz)*1000&&
                neptun_core::nearest_marker(columns_,live_width,hz*neptun_module::units,out);
        };
        const bool manual=markers_.mode==1||markers_.mode==2;
        const bool found=manual?valid_marker(markers_.a_hz,peak):trace_.peak(peak);
        neptun_module::Peak second{};
        const bool have_second=markers_.mode==2&&valid_marker(markers_.b_hz,second);
        if(found){
            char pk[]="PK 0000.000M -00dBFS";
            neptun_measure::format_full_peak(marker_khz((uint64_t(peak.sample.frequency)+1024u)>>11u),peak.sample.level,pk);
            if(manual){pk[0]='M';pk[1]='1';}
            cached_line(p,5,ox+1,oy+32,231,yellow,std::string_view{pk},full);
        }else cached_line(p,5,ox+1,oy+32,231,yellow,manual?"M1 OUTSIDE / NO DATA":"NO CURRENT DATA",full);

        if(full)p.draw_rectangle(Rect{x-1,top-1,207,h+2},Color::grey());
        if(full)for(unsigned j=0;j<=4;++j){
            const unsigned db=j*depth/4u;
            char tick[4];tick[0]=j?'-':' ';tick[1]=char('0'+db/10u);tick[2]=char('0'+db%10u);tick[3]=0;
            const int gy=top+int(j*unsigned(h-1)/4u);
            int ty=gy-7;if(ty<top)ty=top;if(ty>top+h-16)ty=top+h-16;
            draw_literal(p,Point{ox,ty},grey,tick);
        }
        const unsigned m1=manual&&found?unsigned(peak.column):neptun_a05::no_row;
        const unsigned m2=have_second?unsigned(second.column):neptun_a05::no_row;
        unsigned horizontal=neptun_a05::no_row;
        if(markers_.mode==2){
            neptun_core::Delta delta{};
            if(found&&have_second&&neptun_core::delta_marker(peak,second,delta)){
                neptun_export::Line l;
                const bool neg=delta.frequency<0;
                const uint64_t mag=uint64_t(neg?-delta.frequency:delta.frequency);
                l.str("D ");l.s64(neg?-int64_t((mag+1024u)>>11u):int64_t((mag+1024u)>>11u));l.str("Hz ");
                l.s64(delta.level_db);l.str("dB");
                if(!delta.same_generation)l.ch('*');
                if(!peak.sample.level||peak.sample.level==80||!second.sample.level||second.sample.level==80)l.ch('~');
                cached_line(p,6,ox+1,oy+48,231,yellow,std::string_view{l.data,l.len},full);
            }else cached_line(p,6,ox+1,oy+48,231,yellow,"M2 OUTSIDE / NO DATA",full);
        }else if(markers_.mode==3){
            neptun_export::Line l;l.str("H ");l.s64(markers_.level);l.str("dBFS");
            int delta=0;
            if(found&&neptun_core::horizontal_delta(peak,markers_.level,delta)){l.str(" D ");l.s64(delta);l.str("dB");if(!peak.sample.level||peak.sample.level==80)l.ch('~');}
            if(unsigned(-markers_.level)<=depth)horizontal=neptun_a05::plot_y(unsigned(80+markers_.level),depth,unsigned(h));
            else l.str(" OUT");
            cached_line(p,6,ox+1,oy+48,231,yellow,std::string_view{l.data,l.len},full);
        }
        const neptun_module::Frequency step=160000000u>>channel_.fft_shift;
        const bool dense=uint64_t(channel_.stop_khz-channel_.start_khz)*2048000u>=uint64_t(step)*live_width;
        neptun_a05::raster_columns(columns_,next_runs_,depth,unsigned(h),step,dense);
        const unsigned peak_col=found?unsigned(peak.column):neptun_a05::no_row;
        const unsigned py=found?neptun_a05::plot_y(peak.sample.level,depth,unsigned(h)):0;
        const unsigned peak_top=py>6?py-6:0;
        for(unsigned col=0;col<live_width;++col){
            const bool vertical=col==m1||col==m2;
            const bool prior_vertical=col==last_m1_||col==last_m2_;
            const unsigned tick=col==peak_col?peak_top:neptun_a05::no_row;
            const unsigned prior_tick=col==last_peak_col_?last_peak_top_:neptun_a05::no_row;
            if(!full&&next_runs_[col].same(old_runs_[col])&&vertical==prior_vertical&&tick==prior_tick&&horizontal==last_horizontal_)continue;
            for(unsigned row=0;row<unsigned(h);++row){
                const unsigned layer=neptun_a05::pixel_layer(next_runs_[col],col,row,unsigned(h),vertical,horizontal,tick);
                column_buf_[row]=layer==3?Color::yellow():layer==2?Color::cyan():layer==1?Color::grey():Color::black();
            }
            portapack::display.start_pixels(Rect{x+int(col),top,1,h});
            portapack::display.stream_pixels(column_buf_,unsigned(h));
            old_runs_[col]=next_runs_[col];
        }
        last_m1_=m1;last_m2_=m2;last_peak_col_=peak_col;last_peak_top_=peak_top;last_horizontal_=horizontal;
        last_top_=top;last_x_=x;last_h_=h;last_depth_=depth;render_valid_=true;
    }
    void paint(Painter& p) override {
        const auto r=screen_rect();
        if(keypad_)paint_keypad(p,r);else paint_live(p,r);
    }
private:
    neptun_config::Channel channel_{};
    neptun_module::Trace trace_{};
    neptun_a05::Markers markers_{};
    neptun_a05::KeypadEntry entry_{};
    unsigned key_index_{0},touch_key_{15},quick_index_{0},quick_touch_{10};
    int quick_delta_{0};bool keypad_{false},keypad_db_{false},quick_edit_{false};
    neptun_module::Column columns_[live_width]{};
    neptun_a05::ColumnRun old_runs_[live_width]{},next_runs_[live_width]{};
    Color column_buf_[neptun_a05::plot_max_height]{};
    char text_cache_[7][29]{};
    uint16_t text_bg_[7]{},text_fg_[7]{};
    unsigned last_m1_{255},last_m2_{255},last_peak_col_{255},last_peak_top_{255},last_horizontal_{255},last_depth_{0};
    int last_top_{0},last_x_{0},last_h_{0};bool render_valid_{false};
};
class M4LabView final : public View {
public:
    explicit M4LabView(NavigationView& nav);
    M4LabView(const M4LabView&)=delete;
    M4LabView& operator=(const M4LabView&)=delete;
    ~M4LabView() override {shutdown_owned();if(settings_pending_)save_settings();}
    std::string title() const override {return "n-SPECTR";}
    void focus() override {if(plot.keypad_active())plot.focus();else if(setup_)setup_step.focus();else if(live_running_)stop_button.focus();else start_button.focus();}
private:
    LabState state_{LabState::Cold};
    bool owned_{false};
    uint32_t seq_{0},gaps_{0};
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
    void accept_number(unsigned field,int64_t hz);
    neptun_a05::Markers markers_{},draft_markers_{};
    void cancel_setup();
    void change_setting(int d);
    void save_measurement();
    Text setup_title{{4,0,232,16},"SETUP / RF OFF    A05-F5-F2"};
    Text setup_row{{4,36,232,16},"START"};
    Text setup_value{{4,56,232,16},"---"};
    Text setup_range{{4,76,232,16},"---"};
    Text setup_info{{4,96,232,16},"20 MS/s FFT256"};
    Text setup_result{{4,116,232,16},""};
    Button setup_step{{4,136,232,22},"KEY / LOAD",false};
    Button setup_next{{4,160,232,26},"NEXT",false};
    Button setup_minus{{4,190,112,30},"-",false};
    Button setup_plus{{124,190,112,30},"+",false};
    Button setup_done{{4,234,112,26},"APPLY",false};
    Button setup_cancel{{4,264,232,26},"CANCEL",false};
    Button setup_save{{124,234,112,26},"CSV",false};
    Button setup_button{{82,278,72,26},"SET",false};
    const char* live_block_reason() const;
    void measure_live();
    void stop_live();
    SpectrumPlot plot{};
    Text frame_line{{4,16,232,16},"NO FRAME"};
    void visibility();
    char status_cache_[30]{},note_cache_[30]{};
    static void cached_text(Text& t,char* cache,std::string_view value);
    void set_status(std::string_view v){cached_text(status,status_cache_,v);}
    void set_note(std::string_view v){cached_text(note,note_cache_,v);}
    bool channel_empty() const;
    void show_frame(uint32_t fft_ticks);
    uint32_t last_{0};
    void start();
    void stop();
    void sample();
    void render(Text& t,uint32_t n);
    void shutdown_owned();
    Text status{{4,244,232,16},"BENCH / RF OFF"};
    Text note{{4,260,232,16},"START / SET / EXIT"};
    Button start_button{{4,278,72,26},"START",false};
    Button stop_button{{4,278,72,26},"STOP",false};
    Button exit_button{{164,278,72,26},"EXIT",false};
    MessageHandlerRegistration frame_handler{Message::ID::DisplayFrameSync,[this](const Message* const){sample();}};
    neptun_profile::Profile profile_candidate_{};
    unsigned slot_=1,index_=0;
    static constexpr unsigned setup_fields=neptun_a05::setup_count;
    unsigned setup_ordinal_{0};
    bool settings_pending_{false},resume_quick_{false};
    uint32_t settings_changed_{0};
    void quick_apply(const neptun_config::Channel& c,const neptun_a05::Markers& m,bool resume);
    void flush_settings();
    static void show_hz(Text& t,uint64_t hz,const char* prefix){
        char line[30];axis_hz(line,hz,prefix);t.set(std::string_view{line});
    }
    void bind_button(Button& b);
    void bind_exit(NavigationView& nav);
    void button_selected(Button& b);
    void load_profile();
    neptun_a05::SettingsRecord saved_settings_{};
    unsigned settings_slot_{1};
    void load_settings();
    bool save_settings();
};
M4LabView::M4LabView(NavigationView& nav){
    add_children({&frame_line,&plot,&status,&note,&start_button,&stop_button,&exit_button,
                  &setup_title,&setup_row,&setup_value,&setup_range,&setup_info,&setup_result,&setup_step,&setup_next,&setup_minus,&setup_plus,&setup_done,&setup_cancel,&setup_save,&setup_button});
    bind_button(setup_button);
    bind_button(setup_step);
    bind_button(setup_cancel);
    bind_button(setup_next);
    bind_button(setup_minus);
    bind_button(setup_plus);
    bind_button(setup_done);
    bind_button(setup_save);
    bind_button(start_button);
    bind_button(stop_button);
    bind_exit(nav);
    load_settings();
    plot.set_channel(channel_);plot.set_markers(markers_);
    if(const auto* why=live_block_reason())set_status(why);
    visibility();
}
__attribute__((noipa,flatten)) void M4LabView::bind_button(Button& b){
    b.on_select=[this](Button& button){button_selected(button);};
}
__attribute__((noipa,flatten)) void M4LabView::bind_exit(NavigationView& nav){
    exit_button.on_select=[this,&nav](Button&){if(state_!=LabState::Error)nav.pop();};
}
__attribute__((noipa)) void M4LabView::button_selected(Button& b){
    if(&b==&setup_button){setup_open();}
    else if(&b==&setup_step){cycle_step();}
    else if(&b==&setup_cancel){cancel_setup();}
    else if(&b==&setup_next){setup_ordinal_=(setup_ordinal_+1u)%setup_fields;edit_field_=neptun_a05::setup_field(setup_ordinal_);setup_refresh();}
    else if(&b==&setup_minus){change_setting(-1);}
    else if(&b==&setup_plus){change_setting(1);}
    else if(&b==&setup_done){setup_close();}
    else if(&b==&setup_save){save_measurement();}
    else if(&b==&start_button){start();}
    else if(&b==&stop_button){stop();}
}
__attribute__((noipa)) void M4LabView::cached_text(Text& t,char* cache,std::string_view value){
    if(value.size()>=30){cache[0]=0;t.set(value);return;}
    bool changed=cache[value.size()]!=0;
    for(unsigned i=0;i<value.size();++i)if(cache[i]!=value[i])changed=true;
    if(!changed)return;
    for(unsigned i=0;i<value.size();++i)cache[i]=value[i];
    cache[value.size()]=0;t.set(value);
}
void M4LabView::visibility(){
    plot.invalidate();
    const bool keypad=plot.keypad_active();
    const bool show_setup=setup_&&!keypad;
    frame_line.hidden(!show_setup);
    plot.hidden(setup_&&!keypad);
    status.hidden(setup_||keypad);note.hidden(setup_||keypad);sync_run_button();
    exit_button.hidden(setup_||keypad);setup_button.hidden(setup_||keypad);
    setup_title.hidden(!show_setup);setup_row.hidden(!show_setup);setup_value.hidden(!show_setup);
    setup_range.hidden(!show_setup);setup_info.hidden(!show_setup);setup_result.hidden(!show_setup);
    setup_next.hidden(!show_setup);setup_step.hidden(!show_setup);setup_cancel.hidden(!show_setup);
    setup_minus.hidden(!show_setup);setup_plus.hidden(!show_setup);setup_done.hidden(!show_setup);setup_save.hidden(!show_setup);
    set_dirty();
}
// One shared bounded read and close; callers own an already opened FIL.
static __attribute__((noipa)) bool read_exact_close(FIL& file,void* data,UINT length){
    UINT count=0;
    const auto result=f_read(&file,data,length,&count);
    const auto closed=f_close(&file);
    return result==FR_OK&&count==length&&closed==FR_OK;
}
static __attribute__((noipa)) unsigned read_settings_slot(FIL& file,unsigned slot,neptun_a05::SettingsRecord& data){
    const char16_t* path=slot?u"/NEPTUN/NSPECTR1.CFG":u"/NEPTUN/NSPECTR0.CFG";
    const auto opened=f_open(&file,reinterpret_cast<const TCHAR*>(path),FA_READ);
    if(opened!=FR_OK)return opened==FR_NO_FILE||opened==FR_NO_PATH?0:2;
    if(f_size(&file)!=neptun_a05::SettingsRecord::size){f_close(&file);return 2;}
    return read_exact_close(file,data.bytes,neptun_a05::SettingsRecord::size)?1:2;
}
__attribute__((noipa)) void M4LabView::load_settings(){
    neptun_a05::encode_settings(saved_settings_,0,channel_,reference_,markers_);
    bool found=false,bad=false;
    neptun_a05::SettingsRecord candidate;
    FIL file{};
    for(unsigned slot=0;slot<2;++slot){
        const unsigned r=read_settings_slot(file,slot,candidate);
        if(!r)continue;
        if(r!=1){bad=true;continue;}
        neptun_config::Channel c;neptun_cal::Reference ref;neptun_a05::Markers m;
        if(!neptun_a05::decode_settings(candidate,c,ref,m)){bad=true;continue;}
        if(!found||neptun_a05::newer_generation(neptun_a05::get32(candidate.bytes+4),neptun_a05::get32(saved_settings_.bytes+4))){
            found=true;settings_slot_=slot;saved_settings_=candidate;channel_=c;reference_=ref;markers_=m;
        }
    }
    if(!found&&bad)set_status("SETTINGS DEFAULT / RF OFF");
}
__attribute__((noipa)) bool M4LabView::save_settings(){
    if(state_==LabState::Error||live_running_||rx_enabled_||record_open_||(owned_&&!live_quiet_))return false;
    neptun_a05::SettingsRecord next;
    if(!neptun_a05::encode_settings(next,neptun_a05::get32(saved_settings_.bytes+4)+1u,channel_,reference_,markers_))return false;
    if(neptun_a05::same_payload(next,saved_settings_))return true;
    const auto dir=f_mkdir(reinterpret_cast<const TCHAR*>(u"/NEPTUN"));
    if(dir!=FR_OK&&dir!=FR_EXIST)return false;
    const unsigned slot=settings_slot_^1u;
    const char16_t* path=slot?u"/NEPTUN/NSPECTR1.CFG":u"/NEPTUN/NSPECTR0.CFG";
    FIL file{};
    if(f_open(&file,reinterpret_cast<const TCHAR*>(path),FA_WRITE|FA_CREATE_ALWAYS)!=FR_OK)return false;
    UINT written=0;
    const bool complete=f_write(&file,next.bytes,neptun_a05::SettingsRecord::size,&written)==FR_OK&&written==neptun_a05::SettingsRecord::size;
    const auto synced=f_sync(&file);
    const auto closed=f_close(&file);
    if(!complete||synced!=FR_OK||closed!=FR_OK)return false;
    // Verify the freshly written alternate slot before advancing the generation.
    neptun_a05::SettingsRecord check;
    if(read_settings_slot(file,slot,check)!=1)return false;
    for(unsigned i=0;i<neptun_a05::SettingsRecord::size;++i)if(check.bytes[i]!=next.bytes[i])return false;
    saved_settings_=next;settings_slot_=slot;return true;
}
__attribute__((noipa)) void M4LabView::load_profile(){
    if(!setup_||live_running_||plot.keypad_active())return;
    char16_t filename[]=u"/NEPTUN/MULTIBAND/PROFILES/profile_01.json";
    static_assert(sizeof(filename)/sizeof(filename[0])==43,"filename extent");
    filename[35]=u'0';filename[36]=static_cast<char16_t>(u'0'+slot_);
    FIL file{};
    if(f_open(&file,reinterpret_cast<const TCHAR*>(filename),FA_READ)!=FR_OK){
        text_literal(setup_result,"FILE OPEN ERROR");return;
    }
    const auto length=f_size(&file);
    if(!length||length>neptun_profile::max_file){f_close(&file);text_literal(setup_result,"FILE SIZE ERROR");return;}
    auto* raw=static_cast<char*>(chHeapAlloc(nullptr,static_cast<size_t>(length)));
    if(!raw){f_close(&file);text_literal(setup_result,"PROFILE NO MEMORY");return;}
    const bool complete=read_exact_close(file,raw,static_cast<UINT>(length));
    const bool valid=complete&&neptun_profile::Reader(raw,static_cast<size_t>(length)).parse(profile_candidate_);
    chHeapFree(raw);
    if(!complete){text_literal(setup_result,"FILE READ ERROR");return;}
    if(!valid){text_literal(setup_result,"INVALID PROFILE");return;}
    if(index_>=profile_candidate_.count){text_literal(setup_result,"BAND NOT FOUND");return;}
    const auto& band=profile_candidate_.bands[index_];
    const auto result=neptun_a05::apply_profile_range(draft_,band.start,band.stop);
    if(result!=neptun_a05::NumberResult::Ok){
        text_literal(setup_result,result==neptun_a05::NumberResult::Grid?"NEED EXACT 1 kHz GRID":"INVALID FREQ / RANGE");return;
    }
    char name[29];neptun_profile::display_name(band.name,name,sizeof name);
    setup_result.set(std::string_view{name});setup_refresh();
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
    const bool hide=setup_||plot.keypad_active();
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
        set_status(why);set_note("RF OFF / EXIT");return;
    }
    captured_valid_=false;plot.clear();
    const bool wide=neptun_config::wide(channel_);
    neptun_module::Tile first_tile{};
    if((wide&&reference_.enabled)||!prepare_grid()||!grid_.tile(0,first_tile)){
        set_status("RANGE SETUP ERROR");set_note("REF OFF / RETRY");return;
    }
    if(record_open_){
        FileSink sink{&record_file_};
        if(!recording_.begin(sink,grid_,channel_)){close_record();set_status("CSV HEADER ERROR");return;}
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
        set_status("RX TUNE SET ERROR");set_note("RF OFF / EXIT");return;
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
        disable_live_radio();set_status("RX MODEL ERROR");set_note("RF OFF / START");return;
    }
    live_running_=true;state_=LabState::Live;tile_ready_=true;settling_=true;
    set_status(record_open_?"CSV CAPTURE / RX":"RX RUNNING");set_note("NOMINAL / UNCAL");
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
    set_status("RX OWNERSHIP FAULT");set_note("POWER OFF");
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
        disable_live_radio();state_=LabState::Stopped;set_status("RX PLAN / MODEL ERROR");return;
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
            FileSink sink{&record_file_};
            if(!recording_.append(sink,tile_index_,captured_bins_,n,first,live_request_,captured_.tick)){
                disable_live_radio();state_=LabState::Stopped;set_status("CSV WRITE ERROR");set_note("INCOMPLETE / RF OFF");return;
            }
            if(plot.trace().complete()){
                const bool ended=recording_.finish(sink);
                const bool closed=close_record();
                disable_live_radio();state_=LabState::Stopped;
                if(seq_!=UINT32_MAX)++seq_;
                show_frame(captured_.fft_ticks);
                set_status(ended&&closed?"CSV COMPLETE / RF OFF":"CSV INCOMPLETE");
                set_note("START / SET / EXIT");start_button.focus();return;
            }
        }
        ++tile_index_;
        if(wide){
            if(plot.trace().complete()){
                captured_config_=channel_;captured_valid_=true;
                if(seq_!=UINT32_MAX)++seq_;
                show_frame(captured_.fft_ticks);
            }
            set_status(record_open_?"CSV CAPTURE / RX":plot.trace().complete()?"SWEEP / NOMINAL":"SWEEP / MIXED AGE");
            set_note("NOMINAL / UNCAL");return;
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
        set_status("RX RUNNING");
        int dbm10=0;
        if(calibration_.estimate10(channel_,captured_diag_,dbm10)){
            char line[]="CAL -000.0 dBm";
            neptun_cal::format_dbm10(dbm10,line);set_note(std::string_view{line});
        }else if(reference_.enabled){
            set_note(neptun_cal::near_reference(channel_,captured_diag_)?"REF MATCH / UNCAL":"REF FREQ/LEVEL ERROR");
        }else set_note("STOP / EXIT");
        return;
    }
    if(gaps_!=UINT32_MAX)++gaps_;
    disable_live_radio();plot.clear();text_literal(frame_line,"NO VALID FRAME");
    state_=LabState::Stopped;set_note("RF OFF / START");
    if(result==neptun_rx_result::Status::NoData)set_status("RX NO DATA");
    else if(result==neptun_rx_result::Status::DmaError)set_status("RX DMA ERROR");
    else set_status("RX FRAME INVALID");
}
void M4LabView::stop_live(){
    if(state_==LabState::Error)return;
    const bool recording=record_open_;
    disable_live_radio();state_=LabState::Stopped;
    set_status("PAUSED / RF OFF");
    set_note(recording?"CSV INCOMPLETE":"START / SET / EXIT");
    start_button.focus();
}

void M4LabView::setup_open(){
    if(state_==LabState::Error)return;
    stop_live();if(live_running_)return;
    flush_settings();plot.clear_quick();
    draft_=channel_;draft_ref_=reference_;draft_markers_=markers_;setup_=true;setup_ordinal_=0;edit_field_=neptun_a05::setup_field(0);
    setup_row.set_style(Theme::getInstance()->fg_cyan);
    setup_value.set_style(Theme::getInstance()->fg_yellow);
    setup_range.set_style(Theme::getInstance()->fg_cyan);
    text_literal(setup_result,neptun_config::wide(channel_)?"CSV: NEW FULL SWEEP":"EDIT / APPLY / SAVE");
    setup_refresh();visibility();setup_step.focus();
}
void M4LabView::setup_refresh(){
    char range[]="0000.000..0000.000M";
    neptun_measure::format_range(range,draft_);
    setup_range.set(std::string_view{range});
    if(edit_field_>=20){
        text_literal(setup_row,edit_field_==20?"11/12 PROFILE FILE":"12/12 PROFILE BAND");
        char label[]="SELECT 01";
        label[8]=char('0'+(edit_field_==20?slot_:index_+1u));
        setup_value.set(std::string_view{label});
        text_literal(setup_info,"KEY: LOAD / APPLY");return;
    }
    char step[]="STEP 0000.000 MHz";
    neptun_measure::format_mhz(step+5,draft_.step_khz);
    if(edit_field_==12)
        setup_info.set(std::string_view{step});
    else if(edit_field_>=16)text_literal(setup_info,"* MIXED AGE / ~ LIMIT");
    else {
        char enbw[]="RBW 000000 Hz";
        unsigned hz=(neptun_config::enbw_millihz(draft_)+500u)/1000u;
        for(int i=9;i>=4;--i){enbw[i]=char('0'+hz%10u);hz/=10u;}
        setup_info.set(std::string_view{enbw});
    }
    unsigned value=0;
    if(edit_field_==4){text_literal(setup_row,"1/12 RF AMP");text_literal(setup_value,draft_.amp?"ON":"OFF");return;}
    else if(edit_field_==5){text_literal(setup_row,"2/12 WINDOW");text_literal(setup_value,draft_.hann==0?"RECT":draft_.hann==1?"HANN":"FLAT TOP");return;}
    else if(edit_field_==6){text_literal(setup_row,"3/12 AVG BLOCKS");value=draft_.average;}
    else if(edit_field_==10){text_literal(setup_row,"4/12 FFT SIZE");value=neptun_config::fft_size(draft_);}
    else if(edit_field_==11){text_literal(setup_row,"5/12 REF MODE");text_literal(setup_value,draft_ref_.enabled?"ON / KNOWN CW":"OFF");return;}
    else if(edit_field_==12){text_literal(setup_row,"6/12 REF FREQ MHz");value=draft_ref_.khz;}
    else if(edit_field_==13){
        text_literal(setup_row,"7/12 REF INPUT dBm");
        char line[]="REF -000.0 dBm";
        neptun_cal::format_dbm10(int(draft_ref_.input_dbm)*10,line);
        setup_value.set(std::string_view{line});return;
    }else if(edit_field_==14){
        text_literal(setup_row,"8/12 CAL +ADD -CLR");
        text_literal(setup_value,calibration_.count==2?"2/2 LOCAL CAL":calibration_.count==1?"1/2 POINTS":"0/2 POINTS");
        return;
    }
    else if(edit_field_==16){text_literal(setup_row,"9/12 MARKER MODE");text_literal(setup_value,draft_markers_.mode==0?"AUTO PEAK":draft_markers_.mode==1?"M1 MANUAL":draft_markers_.mode==2?"M1 / M2 DELTA":"HORIZONTAL");return;}
    else {text_literal(setup_row,"10/12 H LEVEL dBFS");neptun_export::Line l;l.s64(draft_markers_.level);setup_value.set(std::string_view{l.data,l.len});return;}
    if(edit_field_==12){
        char digits[]="0000.000 MHz";
        neptun_measure::format_mhz(digits,value);
        setup_value.set(std::string_view{digits});return;
    }
    render(setup_value,value);
}
void M4LabView::cycle_step(){
    if(!setup_||live_running_||plot.keypad_active())return;
    const unsigned field=edit_field_;
    if(field>=20){load_profile();return;}
    if(field==12){plot.keypad_begin(int64_t(draft_ref_.khz)*1000);visibility();plot.focus();}
    else text_literal(setup_result,"USE + / -");
}
void M4LabView::accept_number(unsigned field,int64_t hz){
    if(!setup_||live_running_||field!=edit_field_)return;
    const auto result=neptun_a05::apply_number(draft_,draft_ref_.khz,draft_markers_,field,hz);
    setup_result.set(result==neptun_a05::NumberResult::Ok?"APPLY TO USE":
                     result==neptun_a05::NumberResult::Grid?"NEED EXACT 1 kHz GRID":
                     "INVALID FREQ / RANGE");
    setup_refresh();
}
void M4LabView::change_setting(int d){
    if(!setup_||live_running_)return;
    if(edit_field_>=20){
        if(edit_field_==20)slot_=1u+(slot_-1u+(d>0?1u:7u))%8u;
        else index_=(index_+(d>0?1u:7u))%8u;
        text_literal(setup_result,"KEY TO LOAD BAND");setup_refresh();return;
    }
    if(edit_field_==11)draft_ref_.enabled=!draft_ref_.enabled;
    else if(edit_field_==12)draft_ref_.khz=neptun_config::adjust(draft_ref_.khz,d,draft_.step_khz,0,neptun_config::max_khz);
    else if(edit_field_==13){
        const int v=int(draft_ref_.input_dbm)+(d>0?1:-1);
        if(v>=-120&&v<=-20)draft_ref_.input_dbm=int16_t(v);
    }else if(edit_field_==14){
        if(d<0){calibration_.clear();text_literal(setup_result,"CAL CLEARED");}
        else if(captured_valid_&&!neptun_config::wide(channel_)&&neptun_config::same_settings(channel_,draft_)&&neptun_cal::same(reference_,draft_ref_)&&
                calibration_.add(captured_config_,captured_diag_))text_literal(setup_result,"CAL POINT ACCEPTED");
        else text_literal(setup_result,"CAL POINT REJECTED");
        setup_refresh();return;
    }else if(edit_field_==16)draft_markers_.mode=uint8_t((draft_markers_.mode+(d>0?1u:3u))%4u);
    else if(edit_field_==19){const int level=draft_markers_.level+d;if(level>=-80&&level<=0)draft_markers_.level=int8_t(level);}
    else neptun_config::edit_draft(draft_,edit_field_,d);
    if(draft_.stop_khz<=draft_.start_khz)text_literal(setup_result,"SET STOP > START");
    else text_literal(setup_result,"APPLY TO USE");
    setup_refresh();
}
void M4LabView::setup_close(){
    if(!setup_)return;
    if(!neptun_config::valid_request(draft_)){
        if(draft_.stop_khz<=draft_.start_khz)text_literal(setup_result,"SET STOP > START");
        else text_literal(setup_result,"INVALID SETTINGS");
        return;
    }
    if(draft_ref_.enabled&&neptun_config::wide(draft_)){text_literal(setup_result,"REF REQUIRES NARROW");return;}
    if(draft_ref_.enabled&&!neptun_cal::valid(draft_ref_,draft_)){text_literal(setup_result,"REF OUTSIDE RANGE");return;}
    const bool changed=!neptun_config::same_settings(channel_,draft_)||!neptun_cal::same(reference_,draft_ref_);
    channel_=draft_;reference_=draft_ref_;markers_=draft_markers_;plot.set_markers(markers_);
    if(changed){captured_valid_=false;plot.set_channel(channel_);}
    setup_=false;
    if(!captured_valid_)text_literal(frame_line,"NO CURRENT FRAME");
    settings_pending_=true;flush_settings();plot.set_quick_channel(channel_);
    visibility();start_button.focus();
}
void M4LabView::cancel_setup(){
    if(!setup_)return;
    draft_=channel_;draft_ref_=reference_;draft_markers_=markers_;setup_=false;
    visibility();start_button.focus();
}
__attribute__((noipa)) void M4LabView::save_measurement(){
    if(setup_&&(!neptun_config::same_settings(channel_,draft_)||!neptun_cal::same(reference_,draft_ref_))){
        text_literal(setup_result,"APPLY / START FIRST");return;
    }
    const bool wide=neptun_config::wide(channel_);
    if(!setup_||live_running_||(!wide&&!captured_valid_)||(owned_&&!live_quiet_)||!neptun_config::valid_request(channel_)){
        text_literal(setup_result,"NO CURRENT FRAME");return;
    }
    // Explicit operator SAVE only. FA_CREATE_NEW never truncates an existing path.
    const auto parent=f_mkdir(reinterpret_cast<const TCHAR*>(u"/NEPTUN"));
    if(parent!=FR_OK&&parent!=FR_EXIST){text_literal(setup_result,"SD DIR ERROR");return;}
    const auto dir=f_mkdir(reinterpret_cast<const TCHAR*>(u"/NEPTUN/MEASUREMENTS"));
    if(dir!=FR_OK&&dir!=FR_EXIST){text_literal(setup_result,"SD DIR ERROR");return;}
    char16_t filename[]=u"/NEPTUN/MEASUREMENTS/F7_0000.csv";
    FRESULT rc=FR_EXIST;
    // Bounded collision search; every open is exclusive.
    for(unsigned attempt=0;attempt<128&&file_no_<10000u;++attempt,++file_no_){
        unsigned n=file_no_;
        for(int i=27;i>=24;--i){filename[i]=char16_t(u'0'+n%10u);n/=10u;}
        rc=f_open(&record_file_,reinterpret_cast<const TCHAR*>(filename),FA_WRITE|FA_CREATE_NEW);
        if(rc!=FR_EXIST)break;
    }
    if(rc!=FR_OK){text_literal(setup_result,rc==FR_EXIST?"NAME LIMIT / RETRY":"SD OPEN ERROR");return;}
    ++file_no_;record_open_=true;
    if(wide){
        setup_=false;visibility();measure_live();
        if(!live_running_){close_record();setup_=true;visibility();text_literal(setup_result,"CSV START ERROR");}
        return;
    }
    FileSink sink{&record_file_};
    const bool complete=neptun_export::encode(sink,captured_config_,captured_,captured_bins_,&captured_diag_,&calibration_);
    const bool closed=close_record();
    if(!complete||!closed){text_literal(setup_result,"CSV INCOMPLETE");return;}
    char label[]="SAVED F7_0000.csv";
    for(unsigned i=0;i<4;++i)label[9+i]=char(filename[24+i]);
    setup_result.set(std::string_view{label});
}

static __attribute__((noipa)) void six_digits(char* d,uint32_t n){
    if(n>999999)n=999999;
    for(int i=5;i>=0;--i){d[i]=static_cast<char>('0'+n%10u);n/=10u;}
}
void M4LabView::render(Text& t,uint32_t n){
    char d[6];six_digits(d,n);t.set(std::string_view{d,sizeof(d)});
}
bool M4LabView::channel_empty() const {
    return neptun_spectrum::empty(shared_memory.bb_data.data);
}
void M4LabView::show_frame(uint32_t fft_ticks){
    char label[]="F000000 T000000 G000000";
    six_digits(label+1,seq_);six_digits(label+9,fft_ticks);six_digits(label+17,gaps_);
    frame_line.set(std::string_view{label,sizeof(label)-1});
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
void M4LabView::start(){measure_live();}
void M4LabView::stop(){stop_live();flush_settings();}
void M4LabView::flush_settings(){
    if(!settings_pending_)return;
    if(save_settings())settings_pending_=false;
    else set_note("SETTINGS SAVE ERROR");
}
__attribute__((noipa)) void M4LabView::quick_apply(const neptun_config::Channel& c,const neptun_a05::Markers& m,bool resume){
    if(state_==LabState::Error||record_open_)return;
    if(!neptun_a05::settings_valid(c,reference_,m)){
        set_note("INVALID / REF RANGE");
        if(resume&&!live_running_)measure_live();
        plot.focus();return;
    }
    const bool changed=!neptun_config::same_settings(channel_,c);
    if(changed&&live_running_){
        if(!live_quiet_){live_fault();return;}
        disable_live_radio();state_=LabState::Stopped;
    }
    channel_=c;markers_=m;plot.set_markers(m);
    if(changed){captured_valid_=false;plot.set_channel(c);}
    else plot.set_quick_channel(c);
    settings_pending_=true;settings_changed_=chTimeNow();
    if(resume&&!live_running_)measure_live();
    plot.focus();
}
void M4LabView::sample(){
    if(plot.keypad_active()){
        const unsigned action=plot.keypad_action();
        if(action){
            const int64_t hz=plot.keypad_hz();plot.keypad_end();
            if(setup_){if(action==1)accept_number(edit_field_,hz);visibility();setup_step.focus();}
            else{
                visibility();
                auto c=channel_;auto m=markers_;
                const bool valid=action!=1||neptun_a05::apply_quick_number(c,m,plot.quick_id(),hz)==neptun_a05::NumberResult::Ok;
                if(action==1&&valid)quick_apply(c,m,resume_quick_);
                else{if(resume_quick_)measure_live();if(!valid)set_note("INVALID / EXACT GRID");plot.focus();}
                resume_quick_=false;
            }
        }
        return;
    }
    if(!setup_){
        const int d=plot.take_delta();const bool edit=plot.take_edit();
        if((d||edit)&&state_!=LabState::Error){
            if(record_open_)set_note("STOP CSV FIRST");
            else if(edit){
                resume_quick_=live_running_;
                if(live_running_){stop_live();if(live_running_)return;}
                plot.keypad_begin(neptun_a05::quick_value(channel_,markers_,plot.quick_id()),neptun_a05::quick_db(plot.quick_id()));
                visibility();plot.focus();return;
            }else{
                auto c=channel_;auto m=markers_;
                if(neptun_a05::adjust_quick(c,m,plot.quick_id(),d))quick_apply(c,m,live_running_);
            }
        }
        if(settings_pending_&&!live_running_&&chTimeNow()-settings_changed_>=MS2ST(1000)){
            settings_changed_=chTimeNow();flush_settings();
        }
    }
    if(!live_running_)return;
    if(!tile_ready_){
        if(!prepare_tile()){disable_live_radio();state_=LabState::Stopped;set_status("RX PLAN / TUNE ERROR");}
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
    CURRENT_HEADER_VERSION,VERSION_MD5,"n-SPECTR",
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v,app_location_t::UTILITIES,-1,{'N','M','E','2'},0
};
}
