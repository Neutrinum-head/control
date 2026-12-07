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
#include "rtc_time.hpp"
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
// Semantic palette shared across the operator surfaces.
struct HunterStyle {
    static Color label(){return Color::cyan();}
    static Color value(){return Color::yellow();}
    static Color selected(){return Color::dark_cyan();}
    static Color selected_text(){return Color::white();}
    static Color information(){return Color::grey();}
    static Color background(){return Color::black();}
    static Color success(){return Color::green();}
    static Color error(){return Color::red();}
};
// Display-only fixed cells: settings and log have their own input surfaces.
class StableText final:public Widget {
public:
    StableText(Rect r,const char* initial,Color fg=HunterStyle::label(),Color bg=HunterStyle::background()):Widget(r),fg_(fg),bg_(bg){set(initial);}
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
    void palette(Color fg,Color bg){
        if(fg_.v!=fg.v||bg_.v!=bg.v){fg_=fg;bg_=bg;set_dirty();}
    }
    void paint(Painter& painter) override {
        const Rect r=screen_rect();const auto& font=style().font;
        const int cw=font.char_width(),lh=font.line_height();
        if(cw<=0||lh<=0||r.height()<lh)return;
        const unsigned width=unsigned(r.width()/cw);
        const unsigned n=width<sizeof cache_?width:sizeof cache_;
        painter.draw_string(Point{r.left(),r.top()},font,fg_,bg_,std::string_view{cache_,n});
        if(int(n)*cw<r.width())painter.fill_rectangle(Rect{r.left()+int(n)*cw,r.top(),r.width()-int(n)*cw,r.height()},bg_);
    }
private:
    char cache_[28]{};
    Color fg_,bg_;
    bool valid_{false};
};
// Read-only details for an immutable, explicitly selected stopped observation.
class DetailPanel final:public Widget {
public:
    explicit DetailPanel(const hunter_bench::Event& event):Widget({4,20,232,184}),event_(event){}
    void paint(Painter& painter) override {
        const auto r=screen_rect();const auto& font=style().font;
        const int cw=font.char_width(),lh=font.line_height();
        if(cw<=0||lh<=0||lh>18)return;
        painter.fill_rectangle(r,HunterStyle::background());
        for(unsigned i=0;i<hunter_bench::detail_rows;++i){
            const int y=r.top()+int(i*18);
            const char* label=hunter_bench::detail_label(i);
            char value[16];if(!hunter_bench::detail_value(event_,i,value,sizeof value))continue;
            unsigned n=0,len=0;while(label[n])++n;while(value[len])++len;
            if(int(n+len+1)*cw>r.width()-8)continue;
            painter.draw_string(Point{r.left()+4,y+2},font,HunterStyle::label(),HunterStyle::background(),std::string_view{label,n});
            painter.draw_string(Point{r.right()-4-int(len)*cw,y+2},font,HunterStyle::value(),HunterStyle::background(),std::string_view{value,len});
        }
    }
private:
    const hunter_bench::Event& event_;
};
// Independent SET surface. Only stopped draft state is edited, never RX.
class SetupPanel final:public Widget {
public:
    SetupPanel(neptun_config::Channel& draft,uint8_t& delta,hunter_bench::ProfileKind& kind,unsigned& slot):
        Widget({4,20,232,184}),draft_(draft),delta_(delta),kind_(kind),slot_(slot){}
    void open(){enabled_=true;row_=0;digit_=7;reset_paint();}
    void close(){enabled_=false;digit_=7;set_focusable(false);}
    void reset_paint(){paint_valid_=false;set_dirty();}
    void changed(){set_dirty();}
    void enable_input(){set_focusable(true);focus();}
    bool on_touch(const TouchEvent e) override {
        if(!enabled_||e.type!=TouchEvent::Type::Start)return false;
        const auto r=screen_rect();
        const int x=e.point.x()-r.left(),y=e.point.y()-r.top();
        const unsigned hit=hunter_bench::panel_row(x,y,hunter_bench::setup_rows,hunter_bench::setup_row_height);
        if(hit>=hunter_bench::setup_rows)return false;
        row_=hit;digit_=7;
        const int cw=style().font.char_width();
        if(cw>0&&row_<2){
            const int start=228-8*cw;
            if(x>=start&&x<228){
                unsigned pos=unsigned((x-start)/cw);
                if(pos!=4)digit_=pos>4?pos-1:pos;
            }
        }
        focus();set_dirty();return true;
    }
    bool on_key(const KeyEvent e) override {
        if(!enabled_)return false;
        if(e==KeyEvent::Up||e==KeyEvent::Down){
            if((e==KeyEvent::Up&&row_==0)||(e==KeyEvent::Down&&row_+1==hunter_bench::setup_rows))return false;
            row_=hunter_bench::bounded_position(row_,hunter_bench::setup_rows,e==KeyEvent::Up?-1:1);
            digit_=7;set_dirty();return true;
        }
        if(e==KeyEvent::Select){
            if(row_<2)digit_=digit_<7?7:3;
            else change(1);
            set_dirty();return true;
        }
        if(e==KeyEvent::Left||e==KeyEvent::Right){
            const int d=e==KeyEvent::Left?-1:1;
            if(row_<2&&digit_<7)digit_=hunter_bench::bounded_position(digit_,7,d);
            else change(d);
            set_dirty();return true;
        }
        if(e==KeyEvent::Back&&digit_<7){digit_=7;set_dirty();return true;}
        return false;
    }
    bool on_encoder(const EncoderEvent e) override {
        if(!enabled_||!e)return false;
        change(e>32?32:e<-32?-32:int(e));set_dirty();return true;
    }
    void paint(Painter& painter) override {
        const auto r=screen_rect();const auto& font=style().font;
        const int cw=font.char_width();
        if(cw<=0||font.line_height()>20)return;
        const bool focused=has_focus();
        for(unsigned i=0;i<hunter_bench::setup_rows;++i){
            const uint32_t value=number(i);
            const bool selected=focused&&i==row_;
            const unsigned cursor=selected?digit_:7u;
            if(paint_valid_&&values_[i]==value&&selected_[i]==selected&&cursors_[i]==cursor)continue;
            values_[i]=value;selected_[i]=selected;cursors_[i]=uint8_t(cursor);
            const int y=r.top()+int(i*hunter_bench::setup_row_height);
            const auto bg=selected?HunterStyle::selected():HunterStyle::background();
            const auto fg=selected?HunterStyle::selected_text():HunterStyle::label();
            painter.fill_rectangle(Rect{r.left(),y,r.width(),int(hunter_bench::setup_row_height)},bg);
            const char* label=i==0?"START MHz":i==1?"STOP MHz":i==2?"STEP MHz":i==3?"LNA dB":i==4?"VGA dB":i==5?"THR +dB":i==6?"PROFILE":"FILE SLOT";
            unsigned label_len=0;while(label[label_len])++label_len;
            painter.draw_string(Point{r.left()+4,y+3},font,fg,bg,std::string_view{label,label_len});
            char data[12];unsigned len=0;
            if(i<3){char freq[9];if(hunter_bench::frequency_text(value,freq)){for(unsigned j=0;j<8;++j)data[j]=freq[j];len=8;}}
            else if(i==6){const char* name=hunter_bench::profile_name(kind_);while(len<sizeof data&&name[len]){data[len]=name[len];++len;}}
            else {hunter_bench::Line l(data,sizeof data);if(l.decimal(value))len=unsigned(l.size());}
            if(!len)continue;
            const int right=r.left()+228-int(len)*cw;
            painter.draw_string(Point{right,y+3},font,selected?HunterStyle::selected_text():HunterStyle::value(),bg,std::string_view{data,len});
            if(i<2&&cursor<7&&len==8){
                const unsigned pos=cursor>=4?cursor+1:cursor;
                painter.draw_string(Point{right+int(pos)*cw,y+3},font,HunterStyle::background(),HunterStyle::value(),std::string_view{data+pos,1});
            }
        }
        paint_valid_=true;
    }
private:
    uint32_t number(unsigned i)const{
        if(i==0)return draft_.start_khz;
        if(i==1)return draft_.stop_khz;
        if(i==2)return draft_.step_khz;
        if(i==3)return draft_.lna;
        if(i==4)return draft_.vga;
        if(i==5)return delta_;
        if(i==6)return uint8_t(kind_);
        return slot_;
    }
    void change(int d){
        if(!d)return;
        const int sign=d>0?1:-1;
        const unsigned count=unsigned(d>0?d:-d);
        for(unsigned j=0;j<count;++j){
            if(row_<2){
                auto& v=row_==0?draft_.start_khz:draft_.stop_khz;
                const unsigned step=digit_<7?hunter_bench::digit_step(7,digit_):draft_.step_khz;
                v=neptun_config::adjust(v,sign,step,0,neptun_config::max_khz);
            }else if(row_==2)neptun_config::edit_draft(draft_,9,sign);
            else if(row_==3||row_==4)neptun_config::edit_draft(draft_,row_-1,sign);
            else if(row_==5)delta_=uint8_t(neptun_config::adjust(delta_,sign,1,1,80));
            else if(row_==6)kind_=hunter_bench::ProfileKind((uint8_t(kind_)+(sign>0?1u:4u))%5u);
            else slot_=neptun_config::adjust(slot_,sign,1,0,9999);
        }
    }
    neptun_config::Channel& draft_;uint8_t& delta_;hunter_bench::ProfileKind& kind_;unsigned& slot_;
    unsigned row_{0},digit_{7};
    uint32_t values_[8]{};bool selected_[8]{};uint8_t cursors_[8]{};
    bool enabled_{false},paint_valid_{false};
};
// Independent read-only LOG panel; selection is bounded and no I/O is triggered by navigation.
class EventList final:public Widget {
public:
    EventList(Rect rect,const hunter_bench::Event* records,const unsigned& total,
              const unsigned& offset,unsigned& index,unsigned rows,unsigned row_height,bool detail,
              const uint8_t* map=nullptr,const hunter_bench::IgnoreList* entries=nullptr):
        Widget(rect),records_(records),total_(total),offset_(offset),index_(index),
        rows_(rows),row_height_(row_height),detail_(detail),map_(map),entries_(entries){}
    void enable(bool enabled){
        enabled_=enabled;set_focusable(enabled);
        if(enabled){changed();reset_paint();}
    }
    void reset_paint(){paint_valid_=false;set_dirty();}
    void changed(){index_=hunter_bench::bounded_position(index_,count(),0);set_dirty();}
    void on_focus() override {set_dirty();}
    void on_blur() override {set_dirty();}
    bool on_touch(const TouchEvent e) override {
        if(!enabled_||e.type!=TouchEvent::Type::Start)return false;
        const auto r=screen_rect();
        const unsigned hit=hunter_bench::panel_row(e.point.x()-r.left(),e.point.y()-r.top(),rows_,row_height_);
        if(hit>=rows_||first()+hit>=count())return false;
        index_=first()+hit;focus();set_dirty();return true;
    }
    bool on_key(const KeyEvent e) override {
        if(!enabled_)return false;
        if(e==KeyEvent::Up||e==KeyEvent::Down){
            if((e==KeyEvent::Up&&!index_)||(e==KeyEvent::Down&&(!count()||index_+1>=count())))return false;
            move(e==KeyEvent::Up?-1:1);return true;
        }
        if(detail_&&(e==KeyEvent::Left||e==KeyEvent::Right)){
            move(e==KeyEvent::Left?-int(rows_):int(rows_));return true;
        }
        return false;
    }
    bool on_encoder(const EncoderEvent e) override {
        if(!enabled_||!e)return false;
        move(int(e));return true;
    }
    void paint(Painter& painter) override {
        const auto r=screen_rect();const auto& font=style().font;
        const int cw=font.char_width(),lh=font.line_height();
        if(cw<=0||lh<=0||unsigned(lh)>row_height_||rows_>7)return;
        const unsigned begin=first(),n=count();
        const bool focused=has_focus();
        if(!paint_valid_)painter.fill_rectangle(r,HunterStyle::background());
        for(unsigned i=0;i<rows_;++i){
            const unsigned absolute=begin+i<n?absolute_at(begin+i):UINT32_MAX;
            const bool active=absolute!=UINT32_MAX&&begin+i==index_&&focused;
            if(paint_valid_&&cached_[i]==absolute&&selected_[i]==active)continue;
            cached_[i]=absolute;selected_[i]=active;
            const int y=r.top()+int(i*row_height_);
            const auto bg=active?HunterStyle::selected():HunterStyle::background();
            painter.fill_rectangle(Rect{r.left(),y,r.width(),int(row_height_)},bg);
            if(absolute==UINT32_MAX){
                if(!n&&!i)painter.draw_string(Point{r.left(),y},font,HunterStyle::information(),bg,"NO STORED RECORDS");
                continue;
            }
            char data[29];
            if(entries_){
                char f[9];if(!hunter_bench::frequency_text(entries_->entries[absolute].khz,f))continue;
                hunter_bench::Line l(data,sizeof data);
                if(!l.literal(f)||!l.literal(" MHz  IGNORE")||!l.add(0))continue;
            }else if(!hunter_bench::row(records_[absolute],data,sizeof data))continue;
            unsigned len=0;while(len<sizeof data-1&&data[len])++len;
            const unsigned limit=unsigned(r.width()/cw);if(len>limit)len=limit;
            painter.draw_string(Point{r.left(),y+(int(row_height_)-lh)/2},font,active?HunterStyle::selected_text():HunterStyle::value(),bg,std::string_view{data,len});
        }
        if(detail_){
            char data[29];hunter_bench::Line l(data,sizeof data);
            if(n&&index_<n){l.add('#');l.decimal(index_+1);l.add('/');l.decimal(n);
                if(!entries_){l.literal(" W ");l.decimal(records_[absolute_at(index_)].width);l.literal(" bins");}}
            else l.literal(entries_?"EMPTY IGNORE":"EMPTY LOG");
            painter.fill_rectangle(Rect{r.left(),r.top()+160,r.width(),24},HunterStyle::background());
            painter.draw_string(Point{r.left()+4,r.top()+160},font,HunterStyle::label(),HunterStyle::background(),std::string_view{data,l.size()});
        }
        paint_valid_=true;
    }
    unsigned count()const{return hunter_bench::list_count(total_,offset_);}
    unsigned selected()const{return index_<count()?absolute_at(index_):UINT32_MAX;}
private:
    unsigned absolute_at(unsigned i)const{return map_?map_[offset_+i]:offset_+i;}
    unsigned first()const{return hunter_bench::list_top(index_,rows_,count());}
    void move(int d){index_=hunter_bench::bounded_position(index_,count(),d);set_dirty();}
    const hunter_bench::Event* records_;const unsigned& total_;const unsigned& offset_;unsigned& index_;
    const unsigned rows_,row_height_;const bool detail_;
    const uint8_t* map_;const hunter_bench::IgnoreList* entries_;
    unsigned cached_[7]{};bool selected_[7]{};
    bool enabled_{false},paint_valid_{false};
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
    void reset_paint(){rendered_=false;rate_dirty_=true;set_dirty();}
    void invalidate(){for(auto& mark:marks_)mark=0;rate_stopped_=false;rate(0,false);reset_paint();}
    void freeze_rate(){if(!rate_stopped_){rate_stopped_=true;rate_dirty_=true;set_dirty();}}
    void rate(uint32_t value,bool valid){
        if(rate_valid_==valid&&rate_==value)return;
        rate_valid_=valid;rate_=value;rate_dirty_=true;set_dirty();
    }
    void paint(Painter& p) override {
        const auto r=screen_rect();const int ox=r.left(),oy=r.top();
        if(!rendered_){
            p.fill_rectangle(r,HunterStyle::background());
            p.draw_rectangle(Rect{ox,oy,232,66},HunterStyle::information());
            for(auto& v:height_)v=0;
            rendered_=true;
        }
        for(unsigned k=0;k<hunter_bench::marker_columns;++k){
            const unsigned height=unsigned(marks_[k])*44u/61u+(marks_[k]==1?1u:0u);
            const auto d=hunter_bench::bar_delta(height_[k],height);
            const int x=ox+1+int(k*229/120);
            if(d.erase_count)p.draw_vline(Point{x,oy+64-int(d.erase_from+d.erase_count-1)},int(d.erase_count),HunterStyle::background());
            if(d.draw_count)p.draw_vline(Point{x,oy+64-int(d.draw_from+d.draw_count-1)},int(d.draw_count),HunterStyle::value());
            height_[k]=uint8_t(height);
        }
        if(rate_dirty_){
            const auto& font=style().font;
            const int cw=font.char_width();
            char text[24];hunter_bench::Line l(text,sizeof text);
            bool ok=l.literal(rate_stopped_?"LAST NOM ":"NOM ");
            if(rate_valid_){
                if(rate_==0)ok=ok&&l.literal("<1");
                else ok=ok&&l.decimal(rate_);
                ok=ok&&l.literal(" MHz/s");
            }else ok=ok&&l.literal("-- MHz/s");
            p.fill_rectangle(Rect{ox+1,oy+1,230,18},HunterStyle::background());
            if(ok&&cw>0&&int(l.size())*cw<=226&&font.line_height()<=18)
                p.draw_string(Point{ox+229-int(l.size())*cw,oy+1},font,HunterStyle::information(),HunterStyle::background(),std::string_view{text,l.size()});
            rate_dirty_=false;
        }
    }
private:
    uint32_t rate_{0};
    bool rate_valid_{false},rate_dirty_{true},rate_stopped_{false};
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
    void focus() override {if(setup_)settings_.focus();else if(log_view_)log_panel_.focus();else if(ignore_view_)ignore_list_.focus();else if(detail_view_)nav_button_.focus();else run_button_.focus();}
    void paint(Painter& painter) override {View::paint(painter);if(setup_)settings_.reset_paint();else if(log_view_)log_panel_.reset_paint();else if(ignore_view_)ignore_list_.reset_paint();else if(detail_view_)detail_panel_.set_dirty();else {panorama.reset_paint();event_list_.reset_paint();}}
private:
    static constexpr uint32_t live_fs=20000000u;
    static_assert(CH_FREQUENCY==1000,"scan-rate unit requires 1kHz system tick");
    bool owned_{false},live_running_{false},live_quiet_{false},rx_enabled_{false};
    bool tile_ready_{false},settling_{false},setup_{false},log_view_{false},ignore_view_{false},detail_view_{false};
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
    unsigned slot_{0},draft_slot_{0},file_no_{0};
    uint32_t pass_started_{0},pass_ticks_{0},capture_ticks_{0},capture_accum_{0};
    bool capture_timing_ok_{true};
    bool timing_valid_{false},pass_usable_{true},presentation_pending_{false};
    uint32_t last_present_{0};
    neptun_module::Grid grid_{};
    uint64_t tile_index_{0};
    uint8_t bins_[256]{};
    hunter_bench::Background last_bg_{};
    hunter_bench::Event history_[32]{};
    unsigned history_count_{0},log_index_{0},archived_count_{0},archived_file_no_{0};
    hunter_bench::Event detail_event_{};
    const unsigned history_begin_{0};
    unsigned live_begin_{0},live_index_{0},visible_count_{0};
    uint8_t visible_indices_[32]{},ignore_indices_[hunter_bench::ignore_capacity]{};
    hunter_bench::IgnoreList ignore_entries_{};
    unsigned ignore_count_{0},ignore_index_{0};uint32_t ignore_candidate_{0};bool candidate_valid_{false};
    uint32_t session_{0};
    FIL io_file_{};
    bool sd_fault_{false},active_writable_{false},active_saved_{false},recovery_pending_{false};
    unsigned active_bank_{1};uint32_t active_revision_{0};
    bool history_full_{false},archive_view_{false};
    unsigned archive_file_{0},archive_row_{0},archive_rows_{0};
    unsigned visible_page_{7};
    hunter_bench::ActiveSettings active_scratch_[2]{};
    uint8_t active_bytes_[hunter_bench::active_bytes]{};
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
    void open_settings();
    void close_panel();
    void report(const char* message);
    bool apply();
    hunter_bench::SlotState read_profile(hunter_bench::Profile& p);
    hunter_bench::SlotState read_record(const char16_t* path,uint8_t* data,unsigned size);
    FRESULT write_record(const char16_t* path,const uint8_t* data,unsigned size,BYTE mode);
    void check_profile();
    void save_profile();
    void load_profile();
    bool emit_csv(bool verify);
    bool verify_csv(unsigned number);
    void save_csv();
    void clear_history();
    void open_detail();
    void browse_archive();
    void move_archive(int file_delta,int row_delta);
    void read_archive();
    void show_log();
    void toggle_log();
    void open_ignore();
    void edit_ignore(bool add);
    void refresh_ignore();
    void show_events();
    void update_panorama();
    void show_settings();
    void show_log_count();
    void show_background();
    void update_timing();
    void present_if_due();
    void adopt_profile(const hunter_bench::Profile& p,unsigned slot);
    hunter_bench::SlotState read_active(unsigned bank,hunter_bench::ActiveSettings& out,bool legacy=false);
    void restore_active();
    bool persist_active();
    bool close_file();
    bool make_dir();
    bool number_path(char16_t* p,unsigned number);
    EventPanorama panorama{};
    SetupPanel settings_{draft_,draft_delta_db_,draft_kind_,draft_slot_};
    EventList log_panel_{{4,20,232,184},history_,history_count_,history_begin_,log_index_,7,22,true};
    EventList event_list_{{4,121,232,64},history_,visible_count_,history_begin_,live_index_,4,16,false,visible_indices_};
    EventList ignore_list_{{4,20,232,184},nullptr,ignore_count_,history_begin_,ignore_index_,7,22,true,ignore_indices_,&ignore_entries_};
    DetailPanel detail_panel_{detail_event_};
    StableText panel_message_{{4,208,232,16},""};
    StableText preview_header{{4,0,232,16},"n-HUNTER STOPPED",HunterStyle::selected_text(),HunterStyle::selected()};
    StableText range_{{4,17,232,16},""};
    StableText frame_line{{4,104,232,16},"MHz      SHAPE   dBFS +dB",HunterStyle::selected_text(),HunterStyle::selected()};
    StableText status{{4,190,232,16},"RF OFF"};
    StableText note{{4,208,232,16},"MARKS: SESSION OBS"};
    StableText field_{{4,224,232,16},""};
    StableText saved_{{156,242,80,16},"UNSAVED",HunterStyle::error()};
    Button run_button_{{4,260,54,26},"START"};
    Button nav_button_{{62,260,54,26},"LOG"};
    Button ignore_{{178,260,58,26},"IGNORE"};
    Button add_ignore_{{4,228,112,28},"ADD SELECTED"};
    Button remove_ignore_{{120,228,112,28},"REMOVE"};
    Button mode_button_{{120,260,54,26},"SET"};
    Button panel_a_{{4,228,54,28},"SAVE"};
    Button panel_b_{{62,228,54,28},"LOAD"};
    Button panel_c_{{120,228,54,28},"ARCH"};
    Button panel_d_{{178,228,58,28},"CLR"};
    MessageHandlerRegistration frame_handler{Message::ID::DisplayFrameSync,[this](const Message* const){sample();}};
};
M4LabView::M4LabView(NavigationView& nav){
    add_children({&preview_header,&range_,&panorama,&frame_line,&event_list_,&status,&note,&field_,&saved_,
                  &settings_,&log_panel_,&ignore_list_,&detail_panel_,&panel_message_,&run_button_,&nav_button_,&ignore_,&add_ignore_,&remove_ignore_,&mode_button_,&panel_a_,&panel_b_,&panel_c_,&panel_d_});
    draft_=channel_;
    volatile hunter_bench::Profile* initial=&profile_;
    initial->start_khz=channel_.start_khz;initial->stop_khz=channel_.stop_khz;
    initial->lna=channel_.lna;initial->vga=channel_.vga;initial->delta_db=hunter_bench::default_delta_db;
    initial->kind=hunter_bench::ProfileKind::Custom;initial->step_khz=channel_.step_khz;
    (void)nav;
    ignore_.on_select=[this](Button&){open_ignore();};
    add_ignore_.on_select=[this](Button&){edit_ignore(true);};
    remove_ignore_.on_select=[this](Button&){edit_ignore(false);};
    panel_a_.on_select=[this](Button&){if(archive_view_)move_archive(-1,0);else if(setup_)save_profile();};
    panel_b_.on_select=[this](Button&){if(archive_view_)move_archive(1,0);else if(setup_)load_profile();};
    panel_c_.on_select=[this](Button&){if(archive_view_)move_archive(0,-1);else if(setup_)check_profile();else if(log_view_)save_csv();};
    panel_d_.on_select=[this](Button&){if(archive_view_)move_archive(0,1);else if(log_view_)clear_history();};
    run_button_.on_select=[this](Button&){if(log_view_&&!live_running_)open_detail();else if(!setup_&&!log_view_&&!ignore_view_&&!detail_view_){if(live_running_){disable_live_radio();status.set("STOPPED / NOT LIVE");run_button_.focus();}else measure_live();}};
    nav_button_.on_select=[this](Button&){if(live_running_)return;if(setup_||log_view_||ignore_view_||detail_view_)close_panel();else toggle_log();};
    mode_button_.on_select=[this](Button&){if(live_running_)return;if(setup_)apply();else if(log_view_)browse_archive();else if(!ignore_view_&&!detail_view_)open_settings();};
    restore_active();refresh();
}
void M4LabView::sync_run_button(){
    const bool other=setup_||log_view_||ignore_view_||detail_view_;
    const unsigned page=setup_?1u:log_view_?2u:ignore_view_?3u:archive_view_?5u:detail_view_?4u:live_running_?6u:0u;
    if(visible_page_==page)return;
    const unsigned previous=visible_page_;
    visible_page_=page;
    run_button_.hidden(other&&!log_view_);
    nav_button_.hidden(live_running_);
    mode_button_.hidden(live_running_||ignore_view_||detail_view_);
    ignore_.hidden(other||live_running_);
    add_ignore_.hidden(!ignore_view_);remove_ignore_.hidden(!ignore_view_);
    if(!other||log_view_)run_button_.set_text(log_view_?"DETAIL":live_running_?"STOP":"START");
    if(!live_running_)nav_button_.set_text(other?"BACK":"LOG");
    if(!live_running_&&!ignore_view_&&!detail_view_)mode_button_.set_text(setup_?"APPLY":log_view_?"SD":"SET");
    // START/STOP changes only footer labels; do not reset the live plot or list.
    if((previous==0u&&page==6u)||(previous==6u&&page==0u))return;
    panel_a_.hidden(!setup_&&!archive_view_);panel_b_.hidden(!setup_&&!archive_view_);
    panel_c_.hidden(!setup_&&!log_view_&&!archive_view_);panel_d_.hidden(!log_view_&&!archive_view_);
    if(setup_||archive_view_){panel_a_.set_text(archive_view_?"FILE-":"SAVE");panel_b_.set_text(archive_view_?"FILE+":"LOAD");}
    if(setup_||log_view_||archive_view_)panel_c_.set_text(archive_view_?"ROW-":setup_?"CHECK":"ARCH");
    if(log_view_||archive_view_)panel_d_.set_text(archive_view_?"ROW+":"CLR");
    range_.hidden(other);panorama.hidden(other);frame_line.hidden(other);
    event_list_.hidden(other);event_list_.enable(!other);
    status.hidden(other);note.hidden(other);field_.hidden(other);saved_.hidden(other);
    settings_.hidden(!setup_);log_panel_.hidden(!log_view_);ignore_list_.hidden(!ignore_view_);detail_panel_.hidden(!detail_view_);panel_message_.hidden(!other);
    if(!setup_)settings_.close();
    log_panel_.enable(log_view_);ignore_list_.enable(ignore_view_);
    if(setup_)settings_.reset_paint();else if(!other)panorama.reset_paint();
    set_dirty();
}
void M4LabView::report(const char* message){
    if(setup_||log_view_||ignore_view_||detail_view_)panel_message_.set(message);else status.set(message);
}
void M4LabView::refresh(){
    sync_run_button();
    if(setup_){preview_header.palette(HunterStyle::selected_text(),HunterStyle::selected());preview_header.set("SET / RF OFF");show_settings();return;}
    if(log_view_){preview_header.palette(HunterStyle::selected_text(),HunterStyle::selected());preview_header.set("LOG MHz SHAPE dBFS +dB");show_log();return;}
    if(ignore_view_){preview_header.set("IGNORE / DISPLAY ONLY");refresh_ignore();return;}
    if(detail_view_){preview_header.set(archive_view_?"SD ARCHIVE / RECORDED":"DETAIL / RECORDED");detail_panel_.set_dirty();return;}
    char range[]="0000.000..0000.000M";
    neptun_measure::format_range(range,channel_);range_.set(std::string_view{range});
    preview_header.palette(live_running_?HunterStyle::success():HunterStyle::selected_text(),HunterStyle::background());
    preview_header.set(live_running_?"n-HUNTER ACTIVE":"n-HUNTER STOPPED");
    if(!live_running_){status.palette(HunterStyle::label(),HunterStyle::background());status.set("STOPPED / NOT LIVE");note.set("MARKS: SESSION OBS");}
    show_events();show_log_count();
    saved_.palette(active_saved_?HunterStyle::success():HunterStyle::error(),HunterStyle::background());
    saved_.set(active_saved_?"SAVED":recovery_pending_?"RECOVER":"UNSAVED");
}
void M4LabView::open_settings(){
    if(live_running_||setup_||log_view_||ignore_view_||detail_view_)return;
    setup_=true;draft_=channel_;draft_delta_db_=profile_.delta_db;
    draft_kind_=profile_.kind;draft_slot_=slot_;
    settings_.open();refresh();report("UP/DOWN  DIAL  SEL:DIGIT");settings_.enable_input();
}
void M4LabView::close_panel(){
    if(detail_view_){detail_view_=false;archive_view_=false;log_view_=true;refresh();report("RECORDED / NOT LIVE");log_panel_.focus();return;}
    setup_=false;log_view_=false;ignore_view_=false;refresh();update_panorama();run_button_.focus();
}
bool M4LabView::apply(){
    const hunter_bench::Profile p{draft_.start_khz,draft_.stop_khz,draft_.lna,draft_.vga,draft_delta_db_,draft_kind_,draft_.step_khz};
    if(!hunter_bench::valid(p)||!neptun_config::valid_request(draft_)){report("INVALID RANGE / EDIT");settings_.enable_input();return false;}
    profile_=p;channel_=draft_;slot_=draft_slot_;setup_=false;panorama.invalidate();
    active_saved_=persist_active();
    live_begin_=history_count_;live_index_=0;event_list_.reset_paint();refresh();
    report(active_saved_?"APPLIED / SAVED":"APPLIED / UNSAVED");run_button_.focus();return true;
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
    if(tile_index_==grid_.count()){tile_index_=0;pass_usable_=true;}
    neptun_module::Tile tile{};
    if(!grid_.tile(tile_index_,tile))return false;
    auto& rx=portapack::receiver_model;
    settling_=rx.target_frequency()!=tile.center_hz;
    if(settling_)rx.set_target_frequency(tile.center_hz);
    if(!tune_checked(tile.center_hz))return false;
    last_=chTimeNow();tile_ready_=true;return true;
}
void M4LabView::measure_live(){
    if(live_running_||setup_||log_view_||ignore_view_||detail_view_||session_==UINT32_MAX||!neptun_config::valid_request(channel_))return;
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
    ++session_;log_index_=0;live_begin_=history_count_;live_index_=0;event_list_.reset_paint();panorama.invalidate();show_events();
    pass_started_=chTimeNow();timing_valid_=false;pass_usable_=true;capture_ticks_=0;capture_accum_=0;capture_timing_ok_=true;
    last_present_=pass_started_;presentation_pending_=false;last_bg_={0,hunter_bench::BackgroundState::Invalid};
    preview_header.palette(HunterStyle::success(),HunterStyle::background());preview_header.set("n-HUNTER ACTIVE");status.palette(HunterStyle::label(),HunterStyle::background());status.set("WAIT FOR FRAME");note.set("MARKS: SESSION OBS");sync_run_button();run_button_.focus();
}
void M4LabView::disable_live_radio(){
    live_running_=false;tile_ready_=false;settling_=false;presentation_pending_=false;
    if(rx_enabled_){
        auto& rx=portapack::receiver_model;
        rx.disable();rx_enabled_=false;rx.set_target_frequency(saved_center_);
        rx.set_modulation(saved_mode_);rx.set_sampling_rate(saved_rate_);
        rx.set_baseband_bandwidth(saved_bandwidth_);rx.set_rf_amp(saved_amp_);
        rx.set_lna(saved_lna_);rx.set_vga(saved_vga_);
    }
    // Only present STOPPED after the existing physical shutdown/restore path.
    panorama.freeze_rate();update_panorama();preview_header.palette(HunterStyle::selected_text(),HunterStyle::background());preview_header.set("n-HUNTER STOPPED");show_events();show_log_count();sync_run_button();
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
        if(!live_quiet_||live_block_reason()){live_fault();return;}
        if(!tune_checked(tile.center_hz)){disable_live_radio();status.set("CAPTURE INVALID");return;}
        ++live_request_;
        const neptun_config_wire::Request r{0,0,1,uint8_t(i)};
        if(!neptun_config_wire::publish(shared_memory.bb_data.data,live_request_,r)){live_fault();return;}
        live_quiet_=false;baseband::spectrum_streaming_start();
        const auto result=neptun_rx_result::read(shared_memory.bb_data.data,live_request_);
        live_quiet_=shared_memory.baseband_ready&&shared_memory.baseband_message==nullptr&&
            !shared_memory.m4_panic_msg[0]&&neptun_rx_result::quiescent(result);
        if(!live_quiet_){live_fault();return;}
        if(result!=neptun_rx_result::Status::Complete||
           !neptun_spectrum::read(shared_memory.bb_data.data,page)||
           !hunter_bench::capture_page_current(live_request_,page.seq,i,tick,fft_ticks,page.tick,page.fft_ticks)){
            disable_live_radio();status.set("CAPTURE INCOMPLETE");return;
        }
        if(!i){tick=page.tick;fft_ticks=page.fft_ticks;}
        for(unsigned k=0;k<128;++k)bins_[i*128u+k]=page.bars[k];
    }
    if(!hunter_bench::add_service_ticks(capture_accum_,capture_started,chTimeNow()))capture_timing_ok_=false;
    if(!tune_checked(tile.center_hz)){
        disable_live_radio();status.set("CAPTURE INVALID");return;
    }
    
    hunter_bench::FrameAssessment assessment{};
    if(!hunter_bench::assess_frame(bins_,256,64,192,tile.first,tile.end,profile_.delta_db,assessment)){
        last_bg_=assessment.background;
        disable_live_radio();status.set("FEATURE INPUT INVALID");return;
    }
    last_bg_=assessment.background;
    if(last_bg_.state==hunter_bench::BackgroundState::NoBins||
       last_bg_.state==hunter_bench::BackgroundState::HeadroomLimited)pass_usable_=false;
    bool clock_read=false;
    hunter_bench::WallStamp received{};
    const bool valid=hunter_bench::detect_regions(bins_,256,assessment,
        [&](hunter_bench::Region region){
            hunter_bench::Measurement measured{};
            if(!hunter_bench::measure_region(bins_,256,assessment,region,measured))return false;
            const auto hz=grid_.bin(tile,measured.peak);
            if(hz<0)return false;
            const auto shape=hunter_bench::classify_shape(assessment,region,measured);
            hunter_bench::Event e{uint64_t(hz)>>11u,tick,measured.level,measured.width,shape,session_,profile_,measured.background};
            bool recorded=false;
            for(unsigned j=0;j<history_count_;++j)
                if(hunter_bench::same_observation(history_[j],e)){recorded=true;break;}
            if(!recorded){
                if(history_count_<32){
                    if(!clock_read){
                        const auto dt=rtc_time::now();
                        received.year=dt.year();received.month=dt.month();received.day=dt.day();
                        received.hour=dt.hour();received.minute=dt.minute();received.second=dt.second();
                        clock_read=true;
                    }
                    e.received=received;history_[history_count_++]=e;
                }else history_full_=true;
            }
            return true;
        });
    if(!valid){last_bg_={0,hunter_bench::BackgroundState::Invalid};disable_live_radio();status.set("REGION INVALID");return;}
    update_timing();presentation_pending_=true;++tile_index_;
}
void M4LabView::show_events(){
    if(setup_||log_view_||ignore_view_||detail_view_)return;
    visible_count_=hunter_bench::event_projection(history_,history_count_,live_begin_,ignore_entries_,slot_,visible_indices_);
    frame_line.set("MHz      SHAPE   dBFS +dB");
    event_list_.changed();
}
void M4LabView::update_panorama(){
    panorama.observations(history_,history_count_,session_,channel_.start_khz,channel_.stop_khz);
}
void M4LabView::show_log_count(){
    char line[29];hunter_bench::Line l(line,sizeof line);
    using State=hunter_bench::JournalState;
    const auto state=hunter_bench::journal_state(history_count_,history_full_);
    field_.palette(state==State::Available?HunterStyle::label():HunterStyle::error(),HunterStyle::background());
    if(l.literal(state==State::Loss?"LOSS ":state==State::Full?"FULL ":"LOG ")&&l.decimal(history_count_)&&l.literal("/32 SHOW ")&&
       l.decimal(event_list_.count())&&l.literal(" IGN ")&&l.decimal(hunter_bench::list_count(history_count_,live_begin_)-event_list_.count())&&l.add(0))field_.set(std::string_view{line});
}
void M4LabView::show_background(){
    using State=hunter_bench::BackgroundState;
    if(history_full_){status.palette(HunterStyle::error(),HunterStyle::background());status.set("LOG FULL / RECORDS LOST");return;}
    status.palette(HunterStyle::label(),HunterStyle::background());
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
    const uint32_t now=chTimeNow();
    pass_ticks_=uint32_t(now-pass_started_);pass_started_=now;
    capture_ticks_=capture_accum_;
    const bool service_valid=hunter_bench::valid_service_ticks(capture_ticks_,pass_ticks_,capture_timing_ok_);
    capture_accum_=0;capture_timing_ok_=true;
    uint32_t rate=0;
    timing_valid_=hunter_bench::nominal_rate(channel_.start_khz,channel_.stop_khz,pass_ticks_,pass_usable_&&service_valid,rate);
    panorama.rate(rate,timing_valid_);
}
void M4LabView::present_if_due(){
    if(!presentation_pending_)return;
    const uint32_t now=chTimeNow();
    if(now-last_present_<MS2ST(80))return;
    last_present_=now;presentation_pending_=false;
    show_events();show_log_count();update_panorama();show_background();
    if(!timing_valid_){note.set("SW NOT QUALIFIED");return;}
    char line[29];hunter_bench::Line l(line,sizeof line);
    if(l.literal("SW ")&&l.decimal(pass_ticks_)&&l.literal("ms IPC ")&&
       l.decimal(capture_ticks_)&&l.literal("ms")&&l.add(0))note.set(std::string_view{line});
}
void M4LabView::toggle_log(){
    if(live_running_||setup_||log_view_||ignore_view_||detail_view_)return;
    log_view_=true;refresh();report(history_full_?"LOSS / PARTIAL ARCHIVE":"DIAL / DETAIL / ARCH");log_panel_.focus();
}
void M4LabView::refresh_ignore(){
    ignore_count_=hunter_bench::ignore_projection(ignore_entries_,slot_,ignore_indices_);
    ignore_list_.reset_paint();ignore_list_.changed();
}
void M4LabView::open_ignore(){
    if(live_running_||setup_||log_view_||ignore_view_||detail_view_)return;
    const unsigned selected=event_list_.selected();
    candidate_valid_=selected<history_count_&&selected>=live_begin_;
    if(candidate_valid_)ignore_candidate_=uint32_t(history_[selected].hz/1000u);
    ignore_view_=true;ignore_index_=0;refresh();ignore_list_.focus();
    char data[29],f[9];hunter_bench::Line l(data,sizeof data);
    if(candidate_valid_&&hunter_bench::frequency_text(ignore_candidate_,f)&&l.literal("ADD ")&&l.literal(f)&&l.literal(" MHz")&&l.add(0))report(data);
    else report("SELECT EVENT FIRST / REMOVE");
}
void M4LabView::edit_ignore(bool add){
    if(!ignore_view_||live_running_)return;
    bool changed=false;
    if(add){
        if(!candidate_valid_){report("NO SELECTED EVENT");return;}
        changed=hunter_bench::add_ignore(ignore_entries_,slot_,ignore_candidate_);
    }else{
        const unsigned selected=ignore_list_.selected();
        changed=hunter_bench::remove_ignore(ignore_entries_,selected);
    }
    if(!changed){report("NO CHANGE / FULL / EXISTS");return;}
    active_saved_=persist_active();refresh_ignore();
    report(active_saved_?"IGNORE SAVED":"IGNORE UNSAVED");ignore_list_.focus();
}
void M4LabView::open_detail(){
    if(live_running_||!log_view_)return;
    const unsigned selected=log_panel_.selected();
    if(selected>=history_count_){report("SELECT OBSERVATION");return;}
    detail_event_=history_[selected];log_view_=false;detail_view_=true;
    refresh();report("NOMINAL / CLASS UNKNOWN");nav_button_.focus();
}
void M4LabView::browse_archive(){
    if(live_running_||!log_view_)return;
    archive_view_=true;log_view_=false;detail_view_=true;archive_row_=0;
    archive_file_=archived_count_?archived_file_no_:file_no_?file_no_-1u:0u;
    refresh();read_archive();panel_b_.focus();
}
void M4LabView::move_archive(int file_delta,int row_delta){
    if(live_running_||!archive_view_)return;
    if(file_delta){archive_file_=hunter_bench::bounded_position(archive_file_,10000,file_delta);archive_row_=0;}
    else if(archive_rows_)archive_row_=hunter_bench::bounded_position(archive_row_,archive_rows_,row_delta);
    read_archive();
}
void M4LabView::read_archive(){
    if(live_running_||!archive_view_)return;
    detail_event_.session=0;archive_rows_=0;detail_panel_.set_dirty();
    if(sd_fault_){report("SD FAULT / RESTART");return;}
    char16_t path[]=u"/NEPTUN/HUNTER/L___0000.csv";
    if(!number_path(path,archive_file_)){report("ARCHIVE INDEX ERROR");return;}
    const auto opened=f_open(&io_file_,reinterpret_cast<const TCHAR*>(path),FA_READ);
    bool ok=false;hunter_bench::ArchiveLoss loss=hunter_bench::ArchiveLoss::Unknown;
    if(opened==FR_OK){
        hunter_bench::ArchiveScan scan(archive_row_);
        char chunk[64];UINT got=0;
        const auto expected=f_size(&io_file_);
        unsigned received=0;
        ok=expected<=hunter_bench::archive_row_limit*192u+256u;
        while(ok){
            if(f_read(&io_file_,chunk,sizeof chunk,&got)!=FR_OK||got>sizeof chunk||
               got>expected-received){ok=false;break;}
            received+=got;
            ok=scan.feed(chunk,got);
            if(got<sizeof chunk)break;
        }
        const bool closed=close_file();
        ok=ok&&closed&&received==expected&&scan.finish(detail_event_,archive_rows_,&loss);
    }
    char line[29];hunter_bench::Line l(line,sizeof line);
    if(l.literal("SD #")&&l.decimal(archive_file_)&&
       (ok?(l.literal(" ROW ")&&l.decimal(archive_row_+1u)&&l.add('/')&&l.decimal(archive_rows_)&&
       l.literal(loss==hunter_bench::ArchiveLoss::Loss?" LOSS":loss==hunter_bench::ArchiveLoss::Unknown?" ?":"")):
       l.literal(opened==FR_NO_FILE||opened==FR_NO_PATH?" MISSING":" READ/FORMAT ERR"))&&l.add(0))report(line);
}
void M4LabView::clear_history(){
    if(live_running_||!log_view_)return;
    if(history_count_&&history_count_!=archived_count_){report("ARCHIVE FIRST / NO LOSS");return;}
    const bool verified=history_count_==0||verify_csv(archived_file_no_);
    if(!hunter_bench::can_clear_archive(history_count_,archived_count_,verified)){report("ARCHIVE VERIFY ERROR");return;}
    const bool dropped=history_full_;
    history_count_=0;archived_count_=0;archived_file_no_=0;log_index_=0;history_full_=false;
    live_begin_=0;live_index_=0;visible_count_=0;
    event_list_.reset_paint();log_panel_.reset_paint();panorama.invalidate();
    show_log();report(dropped?"RAM CLEARED / PRIOR LOSS":"RAM CLEARED / SD KEPT");
}
void M4LabView::show_log(){if(log_view_&&!live_running_)log_panel_.changed();}
void M4LabView::show_settings(){if(setup_&&!live_running_)settings_.changed();}
void M4LabView::adopt_profile(const hunter_bench::Profile& p,unsigned slot){
    profile_=p;channel_.start_khz=p.start_khz;channel_.stop_khz=p.stop_khz;
    channel_.lna=p.lna;channel_.vga=p.vga;channel_.step_khz=p.step_khz;slot_=slot;
    draft_=channel_;draft_delta_db_=p.delta_db;draft_kind_=p.kind;draft_slot_=slot;
}
hunter_bench::SlotState M4LabView::read_active(unsigned bank,hunter_bench::ActiveSettings& out,bool legacy){
    using State=hunter_bench::SlotState;
    const auto* path=legacy?(bank?u"/NEPTUN/HUNTER/ACTIVE_B.NHA":u"/NEPTUN/HUNTER/ACTIVE_A.NHA"):
        (bank?u"/NEPTUN/HUNTER/STATE_B.NHA":u"/NEPTUN/HUNTER/STATE_A.NHA");
    const unsigned size=legacy?hunter_bench::legacy_active_bytes:hunter_bench::active_bytes;
    const auto result=read_record(path,active_bytes_,size);
    if(result!=State::Valid)return result;
    return hunter_bench::decode_active(active_bytes_,size,out)?State::Valid:State::Invalid;
}
void M4LabView::restore_active(){
    auto& a=active_scratch_[0];auto& b=active_scratch_[1];
    const auto sa=read_active(0,a),sb=read_active(1,b);
    auto choice=hunter_bench::choose_active(sa,sb,a,b);
    using Mode=hunter_bench::LegacyRestore;
    const auto mode=hunter_bench::legacy_restore(sa,sb);
    if(mode!=Mode::None){
        const auto la=read_active(0,a,true),lb=read_active(1,b,true);
        const auto legacy=hunter_bench::choose_active(la,lb,a,b);
        if(mode==Mode::Initial)choice=legacy;
        else if(legacy.found&&legacy.writable&&!sd_fault_){
            choice=legacy;recovery_pending_=true;
        }
    }
    active_writable_=choice.writable&&!sd_fault_;
    active_bank_=choice.bank;
    if(!choice.found)return;
    const auto& restored=choice.bank?b:a;
    adopt_profile(restored.profile,restored.slot);
    ignore_entries_=restored.ignore;active_revision_=restored.revision;
    active_saved_=!recovery_pending_;
    // During recovery, next write uses the missing STATE bank, preserving
    // the interrupted bank and both legacy files.
    if(recovery_pending_)active_bank_=mode==Mode::InterruptedA?0u:1u;
}
bool M4LabView::persist_active(){
    if(live_running_||sd_fault_||!active_writable_||active_revision_==UINT32_MAX)return false;
    if(!make_dir())return false;
    const unsigned next=active_bank_^1u;
    auto& state=active_scratch_[0];state.profile=profile_;state.slot=slot_;state.revision=active_revision_+1u;state.ignore=ignore_entries_;
    if(!hunter_bench::encode_active(state,active_bytes_,sizeof active_bytes_))return false;
    const auto* path=next?u"/NEPTUN/HUNTER/STATE_B.NHA":u"/NEPTUN/HUNTER/STATE_A.NHA";
    if(write_record(path,active_bytes_,sizeof active_bytes_,FA_CREATE_ALWAYS)!=FR_OK)return false;
    auto& check=active_scratch_[1];
    if(read_active(next,check)!=hunter_bench::SlotState::Valid||check.revision!=state.revision||
       check.slot!=state.slot||!hunter_bench::equal_profile(check.profile,state.profile)||!hunter_bench::equal_ignore(check.ignore,state.ignore)){
        active_writable_=false;return false;
    }
    active_bank_=next;active_revision_=state.revision;recovery_pending_=false;return true;
}
hunter_bench::SlotState M4LabView::read_record(const char16_t* path,uint8_t* data,unsigned size){
    using State=hunter_bench::SlotState;
    if(live_running_||sd_fault_)return State::IoError;
    const auto rc=f_open(&io_file_,reinterpret_cast<const TCHAR*>(path),FA_READ);
    if(rc==FR_NO_FILE||rc==FR_NO_PATH)return State::Missing;
    if(rc!=FR_OK)return State::IoError;
    UINT got=0;
    const bool size_ok=f_size(&io_file_)==size;
    const bool read_ok=!size_ok||f_read(&io_file_,data,size,&got)==FR_OK;
    const bool closed=close_file();
    return hunter_bench::record_read_state(size_ok,read_ok,closed,got,size);
}
FRESULT M4LabView::write_record(const char16_t* path,const uint8_t* data,unsigned size,BYTE mode){
    if(live_running_||sd_fault_)return FR_DISK_ERR;
    const auto opened=f_open(&io_file_,reinterpret_cast<const TCHAR*>(path),FA_WRITE|mode);
    if(opened!=FR_OK)return opened;
    UINT done=0;
    const bool written=f_write(&io_file_,data,size,&done)==FR_OK&&done==size;
    const bool synced=f_sync(&io_file_)==FR_OK;
    const bool closed=close_file();
    return written&&synced&&closed?FR_OK:FR_DISK_ERR;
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
bool M4LabView::number_path(char16_t* p,unsigned number){return hunter_bench::slot_digits(p+19,number);}
void M4LabView::save_profile(){
    if(live_running_||!setup_)return;
    if(sd_fault_){report("SD FAULT / RESTART");return;}
    const hunter_bench::Profile snapshot{draft_.start_khz,draft_.stop_khz,draft_.lna,draft_.vga,draft_delta_db_,draft_kind_,draft_.step_khz};
    uint8_t bytes[hunter_bench::profile_bytes];
    if(!neptun_config::valid_request(draft_)||!hunter_bench::encode(snapshot,bytes,sizeof bytes)||!make_dir()){report("PROFILE / SD ERROR");return;}
    char16_t path[]=u"/NEPTUN/HUNTER/P___0000.nh3";
    if(!number_path(path,draft_slot_)){report("SLOT INVALID");return;}
    const auto rc=write_record(path,bytes,sizeof bytes,FA_CREATE_NEW);
    if(rc!=FR_OK){report(rc==FR_EXIST?"SLOT EXISTS / SELECT NEW":"PROFILE WRITE ERROR");return;}
    uint8_t check[hunter_bench::profile_bytes];
    bool verified=read_record(path,check,sizeof check)==hunter_bench::SlotState::Valid;
    if(verified)for(unsigned i=0;i<sizeof check;++i)if(check[i]!=bytes[i])verified=false;
    report(verified?"PROFILE SAVED / VERIFIED":"PROFILE VERIFY ERROR");
}
hunter_bench::SlotState M4LabView::read_profile(hunter_bench::Profile& p){
    using State=hunter_bench::SlotState;
    if(!setup_||live_running_||sd_fault_)return State::IoError;
    char16_t path[]=u"/NEPTUN/HUNTER/P___0000.nh3";
    if(!number_path(path,draft_slot_))return State::Invalid;
    uint8_t bytes[hunter_bench::profile_bytes];
    const auto result=read_record(path,bytes,sizeof bytes);
    if(result!=State::Valid)return result;
    return hunter_bench::decode(bytes,sizeof bytes,p)?State::Valid:State::Invalid;
}
void M4LabView::check_profile(){
    using State=hunter_bench::SlotState;
    hunter_bench::Profile p{};
    const auto result=read_profile(p);
    report(result==State::Valid?"SLOT VALID / LOAD OR COPY":result==State::Missing?"SLOT EMPTY":result==State::Invalid?"SLOT INVALID":"SD READ ERROR");
}
void M4LabView::load_profile(){
    if(live_running_||!setup_)return;
    using State=hunter_bench::SlotState;
    hunter_bench::Profile p{};
    const auto result=read_profile(p);
    if(result!=State::Valid){report(result==State::Missing?"SLOT EMPTY":result==State::Invalid?"SLOT INVALID":"SD READ ERROR");return;}
    draft_=channel_;draft_.start_khz=p.start_khz;draft_.stop_khz=p.stop_khz;draft_.lna=p.lna;draft_.vga=p.vga;
    draft_delta_db_=p.delta_db;draft_kind_=p.kind;draft_.step_khz=p.step_khz;
    show_settings();report("LOADED DRAFT / APPLY");
}
bool M4LabView::emit_csv(bool verify){
    auto sink=[this,verify](const char* data,size_t size){
        UINT transferred=0;
        if(!verify)return f_write(&io_file_,data,size,&transferred)==FR_OK&&transferred==size;
        // CSV header can be longer than the record scratch. Compare in bounded chunks.
        char check[64];
        while(size){
            const size_t chunk=size>sizeof check?sizeof check:size;
            if(f_read(&io_file_,check,chunk,&transferred)!=FR_OK||transferred!=chunk)return false;
            for(unsigned i=0;i<chunk;++i)if(check[i]!=data[i])return false;
            data+=chunk;size-=chunk;
        }
        return true;
    };
    const char* head=hunter_bench::archive_header();
    unsigned n=0;while(head[n])++n;
    const char* suffix=hunter_bench::archive_loss_suffix();
    unsigned z=0;while(suffix[z])++z;
    bool ok=sink(head,n-1u)&&sink(suffix,z);
    const auto loss=history_full_?hunter_bench::ArchiveLoss::Loss:hunter_bench::ArchiveLoss::NoLoss;
    for(unsigned i=0;i<history_count_&&ok;++i)ok=hunter_bench::csv_row(history_[i],sink,loss);
    return ok;
}
void M4LabView::save_csv(){
    if(live_running_||!log_view_||!history_count_)return;
    if(history_count_==archived_count_&&hunter_bench::archive_reusable(history_count_,archived_count_,verify_csv(archived_file_no_))){
        report(history_full_?"PARTIAL / CLR AVAILABLE":"ARCHIVED / CLR AVAILABLE");return;
    }
    if(!make_dir()){report("CSV DIR ERROR");return;}
    char16_t path[]=u"/NEPTUN/HUNTER/L___0000.csv";
    FRESULT rc=FR_EXIST;
    for(unsigned attempt=0;attempt<128&&file_no_<10000u;++attempt,++file_no_){
        if(!number_path(path,file_no_)){report("CSV OPEN ERROR");return;}
        rc=f_open(&io_file_,reinterpret_cast<const TCHAR*>(path),FA_WRITE|FA_CREATE_NEW);
        if(rc!=FR_EXIST)break;
    }
    if(rc!=FR_OK){report("CSV OPEN ERROR");return;}++file_no_;
    const bool ok=emit_csv(false);
    const bool synced=f_sync(&io_file_)==FR_OK,closed=close_file();
    if(!ok||!synced||!closed){report("ARCHIVE INCOMPLETE");return;}
    const unsigned number=file_no_-1u;
    if(!verify_csv(number)){report("ARCHIVE VERIFY ERROR");return;}
    archived_count_=history_count_;archived_file_no_=number;
    report(history_full_?"PARTIAL / CLR AVAILABLE":"ARCHIVED / CLR AVAILABLE");
}
bool M4LabView::verify_csv(unsigned number){
    if(live_running_||sd_fault_||number>=10000u)return false;
    char16_t path[]=u"/NEPTUN/HUNTER/L___0000.csv";
    if(!number_path(path,number))return false;
    if(f_open(&io_file_,reinterpret_cast<const TCHAR*>(path),FA_READ)!=FR_OK)return false;
    bool verified=emit_csv(true);
    uint8_t extra=0;UINT got=0;
    if(verified)verified=f_read(&io_file_,&extra,1,&got)==FR_OK&&got==0;
    const bool verify_close=close_file();
    return verified&&verify_close;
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
    present_if_due();
    if(!tile_ready_){
        if(!prepare_tile()){disable_live_radio();status.set("RX PLAN / TUNE ERROR");}
        return;
    }
    if(settling_&&!hunter_bench::settled(chTimeNow(),last_,MS2ST(20)))return;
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
