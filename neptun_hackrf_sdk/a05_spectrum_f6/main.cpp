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
#include "calibration_record.hpp"
#include "setup_controls.hpp"
#include "plot_columns.hpp"
#include "stream_export.hpp"
#define NEPTUN_CSV_CLIENT
#include "csv_view.hpp"
#include "csv_wire.hpp"
#include "csv_service.hpp"
#undef NEPTUN_CSV_CLIENT
// Actual live receiver states; historical P06 lab remains in its original source.
enum class LabState { Cold, Live, Error, Stopped };
// Explicit pointer + length prevents out-of-section string_view constructors.
static __attribute__((noipa)) std::string_view local_view(const char* s){
    return {s,std::strlen(s)};
}
static __attribute__((noipa)) bool same_literal(std::string_view v,const char* s,unsigned n){
    return v.size()==n&&std::memcmp(v.data(),s,n)==0;
}
// One shared literal-to-view conversion rather than repeated call-site code.
static __attribute__((noipa)) void text_literal(Text& t,const char* s){
    t.set(local_view(s));
}
static __attribute__((noipa)) void draw_literal(Painter& p,Point pt,const Style& style,const char* s){
    p.draw_string(pt,style,local_view(s));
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
class SpectrumPlot final:public Widget {
public:
    SpectrumPlot(){set_parent_rect({4,0,232,244});set_focusable(true);}
    void set_channel(const neptun_config::Channel& c){channel_=c;view_rate_=0;if(ref_trace_&&!ref_trace_->compatible(c,neptun_config::sample_rate(c))){ref_trace_=nullptr;render_valid_=false;}clear();}
    void reference_trace(const neptun_a05::SavedTrace* p){ref_trace_=p;invalidate();}
    bool restore_trace(const neptun_a05::SavedTrace& saved){
        if(!saved.valid||!trace_.configure(saved.grid,columns_,live_width))return false;
        ref_trace_=nullptr;channel_=saved.config;view_rate_=saved.rate;
        for(unsigned i=0;i<live_width;++i){if(saved.level[i]!=255){columns_[i].frequency=saved.frequency(i);columns_[i].generation=1;columns_[i].level=saved.level[i];columns_[i].valid=true;}}
        invalidate();return true;
    }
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
    void layout(bool main){set_parent_rect({4,0,232,main?276:244});invalidate();}
    void message(bool note,std::string_view v){
        // Routine status is not a permanent screen row. Actual faults, CSV
        // progress and calibrated reference values remain visible.
        if(same_literal(v,"RX RUNNING",10u)||
           same_literal(v,"SWEEP / NOMINAL",15u)||
           same_literal(v,"SWEEP / MIXED AGE",17u)||
           same_literal(v,"PAUSED / RF OFF",15u)||
           same_literal(v,"BENCH / RF OFF",14u)||
           same_literal(v,"NOMINAL / UNCAL",15u)||
           same_literal(v,"START / SET / EXIT",18u)||
           same_literal(v,"STOP / EXIT",11u)||
           same_literal(v,"RF OFF / START",14u)||
           same_literal(v,"RF OFF / EXIT",13u))v={};
        char* p=messages_[note?1:0];const unsigned n=v.size()>29?29:unsigned(v.size());
        bool changed=p[n]!=0;for(unsigned i=0;i<n;++i)if(p[i]!=v[i])changed=true;
        if(!changed)return;
        for(unsigned i=0;i<n;++i)p[i]=v[i];
        p[n]=0;set_dirty();
    }
    void keypad_begin(int64_t hz,unsigned kind=0){
        keypad_db_=kind;
        entry_.prefill(hz);key_index_=0;key_touch_.reset();keypad_=true;set_focusable(true);set_dirty();
    }
    void keypad_end(){key_touch_.reset();keypad_=false;set_dirty();}
    bool keypad_active() const{return keypad_;}
    unsigned keypad_action() const{return entry_.action;}
    int64_t keypad_hz() const{return entry_.hz();}
    unsigned quick_id() const{return neptun_a05::visible_quick_field(quick_index_,markers_);}
    unsigned set_id()const{return csv_page_?25u+set_index_:neptun_a05::settings_row(cal_page_,set_index_);}
    unsigned page_rows()const{return csv_page_?4u:neptun_a05::settings_rows(cal_page_);}
    bool csv_page()const{return csv_page_;}
    void csv_menu(bool enabled,unsigned number){csv_page_=enabled;csv_number_=number;set_index_=0;setting_touch_=10;clear_quick();set_dirty();}
    void csv_number(unsigned number){csv_number_=number;set_dirty();}
    bool cal_page()const{return cal_page_;}
    void calibration_page(bool v){cal_page_=v;set_index_=0;setting_touch_=10;clear_quick();set_dirty();}
    void settings_mode(bool enabled){settings_=enabled;csv_page_=false;calibration_page(false);invalidate();}
    void settings_values(const neptun_cal::Reference& ref,unsigned count,bool clear){ref_=ref;cal_count_=count;cal_clear_=clear;set_dirty();}
    int take_delta(){const int d=quick_delta_;quick_delta_=0;return d;}
    bool take_edit(){const bool v=quick_edit_;quick_edit_=false;return v;}
    void clear_quick(){quick_delta_=0;quick_edit_=false;}
    void set_quick_channel(const neptun_config::Channel& c){channel_=c;set_dirty();}
    bool on_touch(const TouchEvent e) override {
        if(!keypad_){
            const auto r=screen_rect();
            const int x=e.point.x()-r.left(),y=e.point.y()-r.top();
            if(settings_){
                const bool valid=x>=0&&x<232&&y>=24&&y<24+int(page_rows())*18;
                if(e.type==TouchEvent::Type::Start&&valid){clear_quick();set_index_=unsigned((y-24)/18);setting_touch_=set_index_;focus();set_dirty();return true;}
                if(e.type==TouchEvent::Type::End&&setting_touch_<10){quick_edit_=valid&&setting_touch_==unsigned((y-24)/18);setting_touch_=10;return true;}
                return setting_touch_<10;
            }
            const unsigned hit=neptun_a05::quick_hit(x,y);
            if(e.type==TouchEvent::Type::Start){
                if(quick_touch_<12)return true;
                quick_touch_=hit;quick_armed_=hit<12;
                if(quick_armed_){clear_quick();quick_index_=hit;focus();set_dirty();return true;}
                return false;
            }
            if(e.type==TouchEvent::Type::Move&&quick_touch_<12)quick_armed_=hit==quick_touch_;
            if(e.type==TouchEvent::Type::End&&quick_touch_<12){
                quick_edit_=quick_armed_;quick_touch_=12;quick_armed_=false;return true;
            }
            return quick_touch_<12;
        }
        const auto r=screen_rect();
        const unsigned key=neptun_a05::KeypadEntry::hit(e.point.x()-r.left(),e.point.y()-r.top());
        if(e.type==TouchEvent::Type::Start){
            key_touch_.start(key);
            if(key_touch_.key<15){key_index_=key_touch_.key;set_dirty();}
        }else if(e.type==TouchEvent::Type::Move){
            key_touch_.move(e.point.x()-r.left(),e.point.y()-r.top());
        }else if(e.type==TouchEvent::Type::End){
            const unsigned committed=key_touch_.end();
            if(committed<15){key_index_=committed;entry_.key(committed);set_dirty();}
        }
        return true;
    }
    bool on_key(const KeyEvent e) override {
        if(!keypad_){
            if(e==KeyEvent::Select){quick_edit_=true;return true;}
            if(settings_){
                if(e==KeyEvent::Up&&set_index_>0){clear_quick();--set_index_;set_dirty();return true;}
                if(e==KeyEvent::Down&&set_index_+1<page_rows()){clear_quick();++set_index_;set_dirty();return true;}
                return false;
            }
            if(e==KeyEvent::Left||e==KeyEvent::Right){
                clear_quick();quick_index_=(quick_index_+(e==KeyEvent::Left?11u:1u))%12u;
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
        draw_literal(p,Point{x+4,y},yellow,keypad_db_==2?"ENTER -dB MAGNITUDE":keypad_db_==3?"NEW INTEGER":keypad_db_?"NEW VALUE dB":"NEW VALUE MHz");
        p.draw_string(Point{x+4,y+16},yellow,entry_.length?std::string_view{entry_.chars,entry_.length}:std::string_view{"_",1});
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
            const std::string_view label=i<12?std::string_view{&digit,1}:local_view(i==12?"CLR":i==13?"OK":"CANCEL");
            const int tx=bx+(76-int(label.size())*font.char_width())/2;
            const int ty=by+(34-font.line_height())/2;
            p.draw_string(Point{tx,ty},key_style,label);
        }
    }
    void set_markers(const neptun_a05::Markers& v){if(markers_.mode!=v.mode)render_valid_=false;markers_=v;set_dirty();}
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
        if(slot==6){const Style unit{st.font,st.background,Color::cyan()};for(unsigned i=2;i<n;++i)if(line[i]=='G'||line[i]=='M'||line[i]=='k'||line[i]=='H'||line[i]=='z'||line[i]=='d'||line[i]=='B')p.draw_string(Point{x+int(i)*st.font.char_width(),y},unit,std::string_view{line+i,1});}
    }
    __attribute__((noipa)) void quick_text(Painter& p,int x,int y,unsigned ordinal,bool full){
        const unsigned id=neptun_a05::visible_quick_field(ordinal,markers_);
        const int64_t hz=neptun_a05::quick_value(channel_,markers_,id);
        const unsigned mask=1u<<ordinal;
        const bool selected=ordinal==quick_index_&&has_focus();
        if(!full&&quick_cache_[ordinal]==hz&&selected==bool(quick_selected_&mask))return;
        quick_cache_[ordinal]=hz;
        if(selected)quick_selected_|=mask;else quick_selected_&=~mask;
        const char* name=neptun_a05::quick_label(ordinal);
        const Color bg=selected?Color::dark_cyan():Color::black();
        const Style label{style().font,bg,selected?Color::white():Color::cyan()};
        const Style value{style().font,bg,Color::yellow()};
        p.fill_rectangle(Rect{x,y,116,16},bg);
        const auto title=local_view(name);p.draw_string(Point{x,y},label,title);
        const int end=x+int(title.size())*style().font.char_width();
        neptun_a05::KeypadEntry n;n.prefill(hz);
        p.draw_string(Point{end,y},value,std::string_view{n.chars,n.length});
    }
    void paint_live(Painter& p,const Rect& r){
        const int ox=r.left(),oy=r.top();
        const unsigned diagnostics=unsigned(messages_[0][0]!=0)+unsigned(messages_[1][0]!=0);
        const unsigned delta_rows=((markers_.mode&6)==6)+((markers_.mode&24)==24);
        const int x=ox+26,top=oy+50+int(delta_rows+diagnostics)*16,h=r.height()-(top-oy)-66;
        if(r.width()!=232||h<16||h>int(neptun_a05::plot_max_height))return;
        const unsigned depth=channel_.depth;
        const bool full=!render_valid_||last_top_!=top||last_x_!=x||last_h_!=h||last_depth_!=depth||(parent()&&parent()->dirty());
        if(full)p.fill_rectangle(r,Color::black());
        const Style grey{style().font,Color::black(),Color::grey()};
        const Style yellow{style().font,Color::black(),Color::yellow()};
        for(unsigned i=0;i<4;++i)quick_text(p,ox+int(i%2)*116,oy+int(i/2)*16,i,full);
        for(unsigned i=4;i<12;++i)quick_text(p,ox+int(i%2)*116,oy+212+int((i-4)/2)*16,i,full);
        neptun_module::Peak peak{},first{},second{};
        const int64_t lo=int64_t(channel_.start_khz)*1000,hi=int64_t(channel_.stop_khz)*1000;
        const unsigned a=neptun_a05::marker_column(lo,hi,markers_.a_hz),b=neptun_a05::marker_column(lo,hi,markers_.b_hz);
        const neptun_module::Frequency step=view_rate_?(neptun_module::Frequency(view_rate_)<<(3-channel_.fft_shift)):(160000000u>>(channel_.fft_shift+neptun_config::rate_shift(channel_)));
        const bool have_ap=(markers_.mode&1)&&trace_.peak(peak);
        const bool have_first=(markers_.mode&2)&&neptun_a05::marker_sample(columns_,a,markers_.a_hz*neptun_module::units,step,first);
        const bool have_second=(markers_.mode&4)&&neptun_a05::marker_sample(columns_,b,markers_.b_hz*neptun_module::units,step,second);
        const bool found=have_ap||have_first||have_second;
        if(!have_ap){if(have_first)peak=first;else if(have_second)peak=second;}
        if(found){
            char pk[]="PK 0000.000M -00dBFS";
            neptun_measure::format_full_peak(marker_khz((uint64_t(peak.sample.frequency)+1024u)>>11u),peak.sample.level,pk);
            if(have_ap){pk[0]='A';pk[1]='P';}else{pk[0]='M';pk[1]=have_first?'1':'2';}
            if(!view_rate_&&neptun_config::wide(channel_)&&!trace_.complete())pk[2]='*';
            cached_line(p,5,ox+1,oy+32,231,yellow,local_view(pk),full);
        }else cached_line(p,5,ox+1,oy+32,231,yellow,local_view("NO MARKER DATA"),full);

        if(full)p.draw_rectangle(Rect{x-1,top-1,207,h+2},Color::grey());
        if(full)for(unsigned j=0;j<=4;++j){
            const unsigned db=j*depth/4u;
            char tick[4];tick[0]=j?'-':' ';tick[1]=char('0'+db/10u);tick[2]=char('0'+db%10u);tick[3]=0;
            const int gy=top+int(j*unsigned(h-1)/4u);
            int ty=gy-7;if(ty<top)ty=top;if(ty>top+h-16)ty=top+h-16;
            draw_literal(p,Point{ox,ty},grey,tick);
        }
        const unsigned ap=have_ap?unsigned(peak.column):neptun_a05::no_row;
        const unsigned m1=(markers_.mode&2)?(have_first?unsigned(first.column):a):neptun_a05::no_row;
        const unsigned m2=(markers_.mode&4)?(have_second?unsigned(second.column):b):neptun_a05::no_row;
        const unsigned horizontal=(markers_.mode&8)?neptun_a05::plot_y(unsigned(80+markers_.level),depth,unsigned(h)):neptun_a05::no_row;
        const unsigned horizontal2=(markers_.mode&16)?neptun_a05::plot_y(unsigned(80+markers_.level2),depth,unsigned(h)):neptun_a05::no_row;
        unsigned detail_y=oy+48;
        if((markers_.mode&6)==6){
            neptun_core::Delta delta{};
            if(have_first&&have_second&&neptun_core::delta_marker(first,second,delta)){
                neptun_export::Line l;
                const bool neg=delta.frequency<0;
                const uint64_t mag=uint64_t(neg?-delta.frequency:delta.frequency);
                l.str("D ");neptun_a05::grouped_delta(l,neg?-int64_t((mag+1024u)>>11u):int64_t((mag+1024u)>>11u));l.ch(' ');
                l.s64(delta.level_db);l.str("dB");
                if(!delta.same_generation)l.ch('*');
                if(!first.sample.level||first.sample.level==80||!second.sample.level||second.sample.level==80)l.ch('~');
                cached_line(p,6,ox+1,detail_y,231,yellow,std::string_view{l.data,l.len},full);
            }else cached_line(p,6,ox+1,detail_y,231,yellow,"DELTA NO DATA",full);
            detail_y+=16;
        }
        if((markers_.mode&24)==24){
            neptun_export::Line l;l.str("H1 ");l.s64(markers_.level);l.str(" H2 ");l.s64(markers_.level2);l.str(" D ");l.s64(int(markers_.level2)-markers_.level);l.str("dB");
            cached_line(p,7,ox+1,detail_y,231,yellow,std::string_view{l.data,l.len},full);
            detail_y+=16;
        }
        int message_y=detail_y;
        unsigned message_slot=0;
        for(unsigned i=0;i<2;++i)if(messages_[i][0]){
            cached_line(p,message_slot++,ox+1,message_y,231,yellow,local_view(messages_[i]),full);message_y+=16;
        }
        const bool dense=uint64_t(channel_.stop_khz-channel_.start_khz)*2048000u>=uint64_t(step)*live_width;
        neptun_a05::raster_columns(columns_,next_runs_,depth,unsigned(h),step,dense);
        if(full&&ref_trace_)neptun_a05::saved_runs(*ref_trace_,ref_runs_,depth,unsigned(h));
        const unsigned peak_col=found?unsigned(peak.column):neptun_a05::no_row;
        const unsigned py=found?neptun_a05::plot_y(peak.sample.level,depth,unsigned(h)):0;
        const unsigned peak_top=py>6?py-6:0;
        for(unsigned col=0;col<live_width;++col){
            const unsigned vertical=col==m2?2u:col==m1?1u:col==ap?3u:0u;
            const unsigned prior_vertical=col==last_m2_?2u:col==last_m1_?1u:col==last_ap_?3u:0u;
            const unsigned tick=col==peak_col?peak_top:neptun_a05::no_row;
            const unsigned prior_tick=col==last_peak_col_?last_peak_top_:neptun_a05::no_row;
            const auto dirty=neptun_a05::dirty_rows(old_runs_[col],next_runs_[col],unsigned(h),full||last_horizontal2_!=horizontal2,
                prior_vertical,vertical,last_horizontal_,horizontal,prior_tick,tick);
            if(dirty.lo==neptun_a05::no_row)continue;
            const bool vgrid=col==51||col==102||col==153;
            const unsigned q1=unsigned(h-1)/4u,q2=2u*unsigned(h-1)/4u,q3=3u*unsigned(h-1)/4u;
            for(unsigned row=dirty.lo;row<=dirty.hi;++row){
                const unsigned layer=neptun_a05::overlay_layer(next_runs_[col],row,vertical,horizontal,tick);
                column_buf_[row]=vertical==3?Color::yellow():vertical==1?Color::dark_orange():layer==4?Color::magenta():layer==5?Color::green():row==horizontal2?Color::white():layer==3?Color::yellow():layer==2?Color::cyan():ref_trace_&&ref_runs_[col].contains(row)?Color::white():
                    vgrid||row==q1||row==q2||row==q3?Color::grey():Color::black();
            }
            const unsigned count=unsigned(dirty.hi)-dirty.lo+1u;
            portapack::display.start_pixels(Rect{x+int(col),top+int(dirty.lo),1,int(count)});
            portapack::display.stream_pixels(column_buf_+dirty.lo,count);
            old_runs_[col]=next_runs_[col];
        }
        last_ap_=ap;last_horizontal2_=horizontal2;last_m1_=m1;last_m2_=m2;last_peak_col_=peak_col;last_peak_top_=peak_top;last_horizontal_=horizontal;
        last_top_=top;last_x_=x;last_h_=h;last_depth_=depth;render_valid_=true;
    }
    __attribute__((noipa)) void paint_settings(Painter& p,const Rect& r){
        render_valid_=false;
        const int x=r.left(),y=r.top();
        const Style normal{style().font,Color::black(),Color::cyan()};
        const Style selected{style().font,Color::dark_cyan(),Color::white()};
        const Style value{style().font,Color::black(),Color::yellow()};
        p.fill_rectangle(r,Color::black());
        if(csv_page_){
            draw_literal(p,Point{x,y},normal,"CSV / RF OFF");
            for(unsigned i=0;i<4;++i){
                const bool active=i==set_index_&&has_focus();const auto& st=active?selected:normal;const int yy=y+24+int(i)*18;
                if(active)p.fill_rectangle(Rect{x,yy,232,16},st.background);
                draw_literal(p,Point{x,yy},st,i==0?"F7 FILE NUMBER":i==1?"VIEW SAVED":i==2?"COMPARE WITH LIVE":"CLEAR COMPARE");
                if(!i){neptun_export::Line l;l.u32(csv_number_);p.draw_string(Point{x+232-int(l.len)*style().font.char_width(),yy},active?selected:value,std::string_view{l.data,l.len});}
            }
            draw_literal(p,Point{x,y+212},normal,"CSV V5 / V6 ONLY");
            draw_literal(p,Point{x,y+228},normal,"SELECT FILE / ACTION");return;
        }
        draw_literal(p,Point{x,y},normal,cal_page_?"CALIBRATION / RF OFF":"SET / RF OFF      A05-F5-F6 DEV");
        for(unsigned i=0;i<neptun_a05::settings_rows(cal_page_);++i){
            const unsigned id=neptun_a05::settings_row(cal_page_,i);
            const bool active=i==set_index_&&has_focus();
            const auto& st=active?selected:normal;
            const auto& vs=active?selected:value;
            const int yy=y+24+int(i)*18;
            if(active)p.fill_rectangle(Rect{x,yy,232,16},st.background);
            const char* label=id==4?"RF AMP":id==5?"WINDOW":id==6?"AVG BLOCKS":id==10?"FFT SIZE":id==11?"CAL MODE":id==12?"REF MHz":id==13?"INPUT dBm":id==14?(cal_page_?"CAL POINT":"CALIBRATION"):id==16?"AUTO PEAK":id==20?"M1":id==21?"M2":id==22?"H1":"H2";
            draw_literal(p,Point{x,yy},st,label);
            neptun_export::Line l;
            if(id==4)l.str(channel_.amp?"ON":"OFF");
            else if(id==5)l.str(channel_.hann==0?"RECT":channel_.hann==1?"HANN":"FLAT TOP");
            else if(id==6){l.u32(channel_.average);l.str("/8");}
            else if(id==10)l.u32(neptun_config::fft_size(channel_));
            else if(id==11)l.str(ref_.enabled?"ON":"OFF");
            else if(id==12){neptun_a05::KeypadEntry n;n.prefill(int64_t(ref_.khz)*1000);for(unsigned j=0;j<n.length;++j)l.ch(n.chars[j]);}
            else if(id==13)l.s64(ref_.input_dbm);
            else if(id==14){l.u32(cal_count_);l.str(!cal_page_?"/2 OPEN":cal_clear_?"/2 CLEAR":"/2 ADD");}
            else if(neptun_a05::marker_bit(id))l.str(markers_.mode&neptun_a05::marker_bit(id)?"ON":"OFF");
            else l.s64(markers_.level);
            p.draw_string(Point{x+232-int(l.len)*style().font.char_width(),yy},vs,std::string_view{l.data,l.len});
        }
        neptun_export::Line l;l.str("RBW ");l.u32((neptun_config::enbw_millihz(channel_)+500u)/1000u);l.str(" Hz");
        p.draw_string(Point{x,y+212},normal,std::string_view{l.data,l.len});
        draw_literal(p,Point{x,y+228},normal,cal_page_?"REF > EXIT > START > STOP":"SELECT: KEY / CAL");
    }
    void paint(Painter& p) override {
        const auto r=screen_rect();
        if(keypad_)paint_keypad(p,r);else if(settings_)paint_settings(p,r);else paint_live(p,r);
    }
private:
    neptun_config::Channel channel_{};
    neptun_module::Trace trace_{};
    neptun_a05::Markers markers_{};
    neptun_a05::KeypadEntry entry_{};
    unsigned key_index_{0},quick_index_{0},quick_touch_{12};
    neptun_a05::KeypadTouch key_touch_{};
    int quick_delta_{0};bool keypad_{false},quick_edit_{false},settings_{false},cal_clear_{false},quick_armed_{false},cal_page_{false};
    unsigned keypad_db_{0},set_index_{0},cal_count_{0},setting_touch_{10},csv_number_{0};
    bool csv_page_{false};uint32_t view_rate_{0};
    const neptun_a05::SavedTrace* ref_trace_{nullptr};
    neptun_a05::ColumnRun ref_runs_[live_width]{};
    neptun_cal::Reference ref_{};
    neptun_module::Column columns_[live_width]{};
    neptun_a05::ColumnRun old_runs_[live_width]{},next_runs_[live_width]{};
    Color column_buf_[neptun_a05::plot_max_height]{};
    int64_t quick_cache_[12]{};unsigned quick_selected_{0};
    char messages_[2][30]{};
    char text_cache_[8][29]{};
    uint16_t text_bg_[8]{},text_fg_[8]{};
    unsigned last_ap_{255},last_horizontal2_{255},last_m1_{255},last_m2_{255},last_peak_col_{255},last_peak_top_{255},last_horizontal_{255},last_depth_{0};
    int last_top_{0},last_x_{0},last_h_{0};bool render_valid_{false};
};
class M4LabView final : public View {
public:
    explicit M4LabView(NavigationView& nav);
    M4LabView(const M4LabView&)=delete;
    M4LabView& operator=(const M4LabView&)=delete;
    ~M4LabView() override {shutdown_owned();if(settings_pending_)save_settings();}
    std::string title() const override {return "n-SPECTR";}
    void focus() override {if(plot.keypad_active())plot.focus();else if(setup_)plot.focus();else if(live_running_)stop_button.focus();else start_button.focus();}
private:
    LabState state_{LabState::Cold};
    bool owned_{false};
    uint32_t seq_{0},gaps_{0};
    bool live_running_{false},live_quiet_{false},rx_enabled_{false};
    uint32_t live_request_{0},csv_request_{0};
    rf::Frequency saved_center_{0};
    uint32_t saved_rate_{0},saved_bandwidth_{0};
    ReceiverModel::Mode saved_mode_{ReceiverModel::Mode::SpectrumAnalysis};
    uint8_t saved_lna_{0},saved_vga_{0};
    bool saved_amp_{false};
    void capture_live();
    void disable_live_radio();
    void live_fault();
    uint32_t live_fs()const{return neptun_config::sample_rate(channel_);}
    neptun_config::Channel channel_{},captured_config_{};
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
    neptun_cal::Reference reference_{};
    neptun_cal::Diagnostic captured_diag_{};
    neptun_cal::Calibration calibration_{};
    uint32_t applied_rate_{0};
    bool captured_valid_{false},setup_{false};
    unsigned file_no_{0},csv_file_no_{0};
    bool view_active_{false};neptun_a05::SavedTrace saved_trace_{};
    void edit_csv(unsigned id,int d,bool select,int64_t number);
    void open_csv(bool compare);
    bool csv_rpc(neptun_csv_wire::Packet& packet,unsigned op,const uint8_t* data=nullptr,unsigned length=0);
    bool cal_clear_{false};
    void setup_open();
    void setup_refresh();
    void setup_close();
    void edit_setup(int d,bool select,int64_t number=-1);
    neptun_a05::Markers markers_{};
    void save_measurement();
    void csv_status(const char* s){if(setup_)text_literal(setup_result,s);else set_note(s);}
    Text setup_result{{4,260,232,16},""};
    Button setup_cancel{{4,278,112,26},"EXIT",false};
    Button setup_save{{124,278,112,26},"CSV",false};
    Button setup_button{{63,278,55,26},"SET",false};
    const char* live_block_reason() const;
    void measure_live();
    void stop_live();
    SpectrumPlot plot{};
    Text frame_line{{4,244,232,16},"NO FRAME"};
    void visibility();
    void set_status(const char* v){plot.message(false,local_view(v));}
    void set_note(const char* v){plot.message(true,local_view(v));}
    bool channel_empty() const;
    void show_frame(uint32_t fft_ticks);
    uint32_t last_{0};
    void start();
    void stop();
    void sample();
    void shutdown_owned();
    Button start_button{{4,278,55,26},"START",false};
    Button stop_button{{4,278,55,26},"STOP",false};
    Button exit_button{{181,278,55,26},"EXIT",false};
    MessageHandlerRegistration frame_handler{Message::ID::DisplayFrameSync,[this](const Message* const){sample();}};
    bool settings_pending_{false},resume_quick_{false};
    uint32_t settings_changed_{0};
    void quick_apply(const neptun_config::Channel& c,const neptun_a05::Markers& m,bool resume);
    void flush_settings();
    void bind_button(Button& b);
    void bind_exit(NavigationView& nav);
    void button_selected(Button& b);
    neptun_a05::SettingsRecord saved_settings_{};
    unsigned settings_slot_{1};
    unsigned cal_slot_{1};uint32_t cal_generation_{0};
    void load_calibration();bool save_calibration();
    void load_settings();
    bool save_settings();
};
M4LabView::M4LabView(NavigationView& nav){
    add_children({&frame_line,&plot,&start_button,&stop_button,&exit_button,
                  &setup_result,&setup_cancel,&setup_save,&setup_button});
    bind_button(setup_button);
    bind_button(setup_cancel);
    bind_button(setup_save);
    bind_button(start_button);
    bind_button(stop_button);
    bind_exit(nav);
    load_settings();load_calibration();
    neptun_a05::keep_markers_visible(channel_,markers_);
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
    else if(&b==&setup_cancel){setup_close();}
    else if(&b==&setup_save){
        if(setup_){plot.csv_menu(true,csv_file_no_);visibility();plot.focus();return;}
        if(live_running_){if(record_open_){set_note("CSV BUSY");return;}stop_live();}
        save_measurement();
    }
    else if(&b==&start_button){start();}
    else if(&b==&stop_button){stop();}
}
void M4LabView::visibility(){
    const bool keypad=plot.keypad_active();
    plot.layout(!setup_&&!keypad);
    const bool show_setup=setup_&&!keypad;
    frame_line.hidden(!show_setup);
    plot.hidden(false);
    sync_run_button();
    exit_button.hidden(setup_||keypad);setup_button.hidden(setup_||keypad);
    setup_result.hidden(!show_setup);setup_cancel.hidden(!show_setup);
    setup_save.set_parent_rect(show_setup?Rect{124,278,112,26}:Rect{122,278,55,26});setup_save.hidden(keypad||(show_setup&&plot.csv_page()));
    set_dirty();
}
// One shared bounded read and close; callers own an already opened FIL.
static __attribute__((noipa)) bool read_exact_close(FIL& file,void* data,UINT length){
    UINT count=0;
    const auto result=f_read(&file,data,length,&count);
    const auto closed=f_close(&file);
    return result==FR_OK&&count==length&&closed==FR_OK;
}
static __attribute__((noipa)) unsigned read_record(FIL& file,const char16_t* path,void* data,UINT size){
    const auto opened=f_open(&file,reinterpret_cast<const TCHAR*>(path),FA_READ);
    if(opened!=FR_OK)return opened==FR_NO_FILE||opened==FR_NO_PATH?0:2;
    if(f_size(&file)!=size){f_close(&file);return 2;}
    return read_exact_close(file,data,size)?1:2;
}
static const char16_t* record_path(unsigned slot,bool cal){return cal?(slot?u"/NEPTUN/NSCAL1.CFG":u"/NEPTUN/NSCAL0.CFG"):(slot?u"/NEPTUN/NSP6_1.CFG":u"/NEPTUN/NSP6_0.CFG");}
static unsigned read_settings_slot(FIL& file,unsigned slot,neptun_a05::SettingsRecord& data){return read_record(file,record_path(slot,false),data.bytes,data.size);}
static __attribute__((noipa)) bool write_record(const char16_t* path,const void* data,UINT size,void* check){
    const auto dir=f_mkdir(reinterpret_cast<const TCHAR*>(u"/NEPTUN"));
    if(dir!=FR_OK&&dir!=FR_EXIST)return false;
    FIL file{};if(f_open(&file,reinterpret_cast<const TCHAR*>(path),FA_WRITE|FA_CREATE_ALWAYS)!=FR_OK)return false;
    UINT written=0;const bool complete=f_write(&file,data,size,&written)==FR_OK&&written==size;
    const auto synced=f_sync(&file),closed=f_close(&file);
    return complete&&synced==FR_OK&&closed==FR_OK&&read_record(file,path,check,size)==1&&std::memcmp(data,check,size)==0;
}
__attribute__((noipa)) void M4LabView::load_calibration(){
    FIL file{};neptun_a05::CalibrationRecord r;bool found=false,bad=false;
    for(unsigned slot=0;slot<2;++slot){
        const unsigned code=read_record(file,record_path(slot,true),r.bytes,r.size);
        if(!code)continue;
        neptun_cal::Calibration candidate;
        if(code!=1||!neptun_a05::decode_calibration(r,candidate)){bad=true;continue;}
        const auto gen=neptun_a05::get32(r.bytes+4);
        if(!found||neptun_a05::newer_generation(gen,cal_generation_)){found=true;cal_generation_=gen;cal_slot_=slot;calibration_=candidate;}
    }
    if(!found&&bad)set_note("CAL FILE INVALID");
}
__attribute__((noipa)) bool M4LabView::save_calibration(){
    if(state_==LabState::Error||live_running_||rx_enabled_||record_open_||(owned_&&!live_quiet_))return false;
    neptun_a05::CalibrationRecord r,check;const unsigned slot=cal_slot_^1u;
    if(!neptun_a05::encode_calibration(r,cal_generation_+1u,calibration_)||!write_record(record_path(slot,true),r.bytes,r.size,check.bytes))return false;
    cal_slot_=slot;++cal_generation_;return true;
}
__attribute__((noipa)) void M4LabView::load_settings(){
    neptun_a05::encode_settings(saved_settings_,0,channel_,reference_,markers_);
    bool found=false,bad=false;
    neptun_a05::SettingsRecord candidate;
    FIL file{};
    for(unsigned slot=0;slot<2;++slot){
        unsigned r=read_settings_slot(file,slot,candidate);
        if(!r)r=read_record(file,slot?u"/NEPTUN/NSPECTR1.CFG":u"/NEPTUN/NSPECTR0.CFG",candidate.bytes,candidate.size);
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
    const unsigned slot=settings_slot_^1u;neptun_a05::SettingsRecord check;
    if(!write_record(record_path(slot,false),next.bytes,next.size,check.bytes))return false;
    saved_settings_=next;settings_slot_=slot;return true;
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
        int64_t(neptun_config::max_khz)*1000,live_fs(),neptun_config::fft_size(channel_),wide?10000000u:live_fs()))return false;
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
    if(rx.target_frequency()!=center||rx.sampling_rate()!=live_fs())return false;
    applied_rate_=rx.sampling_rate();
    return true;
}
void M4LabView::measure_live(){
    if(live_running_||setup_||state_==LabState::Error||!neptun_config::valid_request(channel_))return;
    if(const auto* why=live_block_reason()){
        set_status(why);set_note("RF OFF / EXIT");return;
    }
    if(view_active_){view_active_=false;plot.set_channel(channel_);}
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
    rx.set_sampling_rate(live_fs());rx.set_baseband_bandwidth(12000000u);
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
            neptun_cal::format_dbm10(dbm10,line);set_note(line);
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
    flush_settings();setup_=true;cal_clear_=false;plot.settings_mode(true);
    text_literal(setup_result,neptun_config::wide(channel_)?"CSV: NEW FULL SWEEP":"RF OFF / EDIT");
    setup_refresh();visibility();plot.focus();
}
void M4LabView::setup_refresh(){
    plot.set_quick_channel(channel_);plot.set_markers(markers_);
    plot.settings_values(reference_,calibration_.count,cal_clear_);
}
void M4LabView::setup_close(){
    if(!setup_)return;
    if(plot.csv_page()){plot.csv_menu(false,csv_file_no_);setup_refresh();visibility();plot.focus();return;}
    if(plot.cal_page()){plot.calibration_page(false);setup_refresh();plot.focus();return;}
    setup_=false;plot.settings_mode(false);flush_settings();
    visibility();start_button.focus();
}
__attribute__((noipa)) void M4LabView::edit_setup(int d,bool select,int64_t number){
    if(!setup_||live_running_||record_open_||state_==LabState::Error)return;
    const unsigned id=plot.set_id();
    if(plot.csv_page()){edit_csv(id,d,select,number);return;}
    if(view_active_&&id!=14&&!neptun_a05::marker_bit(id)){text_literal(setup_result,"START LIVE TO EDIT RF");return;}
    if(id==11&&!reference_.enabled&&neptun_config::wide(channel_)){text_literal(setup_result,"CAL SPAN <=20MHz");return;}
    if(id==11&&!reference_.enabled&&!neptun_cal::valid(reference_,channel_)){text_literal(setup_result,"SET REF INSIDE SPAN");return;}
    if(id==14){
        if(!plot.cal_page()){if(select){plot.calibration_page(true);setup_refresh();}return;}
        if(d)cal_clear_=d<0;
        if(select){
            if(cal_clear_){calibration_.clear();cal_clear_=false;text_literal(setup_result,save_calibration()?"CAL CLEARED / SAVED":"CAL CLEAR SD ERROR");}
            else if(neptun_config::wide(channel_))text_literal(setup_result,"CAL SPAN <=20MHz");
            else if(!reference_.enabled)text_literal(setup_result,"CAL MODE ON FIRST");
            else if(!captured_valid_)text_literal(setup_result,"CAL START / STOP FIRST");
            else if(!neptun_cal::near_reference(captured_config_,captured_diag_))text_literal(setup_result,"CAL REF FREQ/LEVEL ERROR");
            else if(calibration_.count==2)text_literal(setup_result,"CAL FULL / CLEAR");
            else if(calibration_.add(captured_config_,captured_diag_))text_literal(setup_result,calibration_.count<2?"CAL POINT 1 ACCEPTED":save_calibration()?"CAL 2 POINTS SAVED":"CAL VALID / SD ERROR");
            else text_literal(setup_result,"CAL CHECK 10dB / SAME BIN");
        }
        setup_refresh();return;
    }
    if(select&&neptun_a05::setup_numeric(id)){
        plot.keypad_begin(neptun_a05::setup_value(channel_,reference_,markers_,id),id==12?0:id==13||id==19?2:3);
        visibility();plot.focus();return;
    }
    auto c=channel_;auto ref=reference_;auto m=markers_;
    if(!neptun_a05::edit_setup_value(c,ref,m,id,d,select,number)){text_literal(setup_result,id==11?"CAL: NARROW / REF IN BAND":"INVALID / REF RANGE");return;}
    if(!neptun_config::same_settings(c,channel_)||!neptun_cal::same(ref,reference_)){
        captured_valid_=false;plot.set_channel(c);text_literal(frame_line,"NO CURRENT FRAME");
    }
    channel_=c;reference_=ref;markers_=m;
    settings_pending_=true;settings_changed_=chTimeNow();
    text_literal(setup_result,"RF OFF / EDIT");setup_refresh();
}
static void csv_filename(char16_t* path,unsigned n){for(int i=27;i>=24;--i){path[i]=char16_t(u'0'+n%10u);n/=10u;}}
__attribute__((noipa)) void M4LabView::edit_csv(unsigned id,int d,bool select,int64_t number){
    if(id==25){
        if(select){plot.keypad_begin(int64_t(csv_file_no_)*1000000,3);visibility();plot.focus();return;}
        if(number>=0){
            if(number>9999000000LL||number%1000000){text_literal(setup_result,"FILE NUMBER 0..9999");return;}
            csv_file_no_=unsigned(number/1000000);
        }else if(d)csv_file_no_=neptun_config::adjust(csv_file_no_,d,1,0,9999);
        plot.csv_number(csv_file_no_);return;
    }
    if(!select)return;
    if(id==26||id==27)open_csv(id==27);
    else if(id==28){plot.reference_trace(nullptr);text_literal(setup_result,"COMPARE CLEARED");}
}
// Invoke the existing synchronous message only while RF is disabled. A valid
// response acknowledges quiescence even when the parser rejects its input.
__attribute__((noipa)) bool M4LabView::csv_rpc(neptun_csv_wire::Packet& p,unsigned op,const uint8_t* data,unsigned length){
    if(!owned_||!live_quiet_||rx_enabled_||live_running_||record_open_||csv_request_==UINT32_MAX||length>neptun_csv_wire::capacity||live_block_reason())return false;
    p.seq=++csv_request_;p.op=uint8_t(op);p.n=uint8_t(length);
    for(unsigned i=0;i<length;++i)p.data[i]=data[i];
    if(!neptun_csv_wire::write(shared_memory.bb_data.data,p,false))return false;
    live_quiet_=false;baseband::spectrum_streaming_start();
    live_quiet_=shared_memory.baseband_ready&&shared_memory.baseband_message==nullptr&&
        !shared_memory.m4_panic_msg[0]&&shared_memory.bb_data.data[neptun_csv_wire::tag]==0&&
        neptun_csv_wire::read(shared_memory.bb_data.data,p,true)&&p.seq==csv_request_&&p.op==op&&p.n&&p.data[0]<=1;
    return live_quiet_&&p.data[0]==1;
}
__attribute__((noipa)) void M4LabView::open_csv(bool compare){
    if(live_running_||rx_enabled_||record_open_||(owned_&&!live_quiet_)||state_==LabState::Error)return;
    if(compare&&(view_active_||!captured_valid_)){text_literal(setup_result,"LIVE FRAME FIRST");return;}
    if(view_active_){view_active_=false;plot.set_channel(channel_);} // Do not retain a stale pointer during read.
    plot.reference_trace(nullptr);
    FIL file{};char16_t path[]=u"/NEPTUN/MEASUREMENTS/F7_0000.csv";csv_filename(path,csv_file_no_);
    if(f_open(&file,reinterpret_cast<const TCHAR*>(path),FA_READ)!=FR_OK){text_literal(setup_result,"CSV OPEN ERROR");return;}
    using namespace neptun_csv_wire;
    bool ok=f_size(&file)>0&&f_size(&file)<=4194304u&&!live_block_reason();
    if(ok&&!owned_){
        baseband::run_image(portapack::spi_flash::image_tag_t{'N','M','E','2'});
        owned_=true;live_quiet_=true;csv_request_=0;
    }
    Packet packet{};uint8_t buffer[capacity];
    if(ok)ok=csv_rpc(packet,Begin);
    while(ok){UINT n=0;const auto rc=f_read(&file,buffer,sizeof buffer,&n);
        if(rc!=FR_OK){ok=false;break;}if(!n)break;
        ok=csv_rpc(packet,Feed,buffer,n);
    }
    const auto closed=f_close(&file);
    saved_trace_.reset();
    if(ok&&closed==FR_OK)ok=csv_rpc(packet,Finish)&&csv_rpc(packet,Meta)&&decode_meta(saved_trace_,packet);
    else ok=false;
    for(uint8_t page=0;ok&&page_size(page);++page)
        ok=csv_rpc(packet,Page,&page,1)&&decode_page(saved_trace_,packet,page);
    if(owned_&&!live_quiet_){live_fault();return;}
    if(owned_&&csv_request_&&!csv_rpc(packet,Abort))ok=false;
    if(owned_&&!live_quiet_){live_fault();return;}
    if(!ok){text_literal(setup_result,"CSV INVALID / INCOMPLETE");return;}
    saved_trace_.valid=true;
    if(compare){
        if(!saved_trace_.compatible(channel_,live_fs())){text_literal(setup_result,"CSV SETTINGS MISMATCH");return;}
        plot.reference_trace(&saved_trace_);
    }else{
        if(!plot.restore_trace(saved_trace_)){text_literal(setup_result,"CSV VIEW ERROR");return;}
        channel_=saved_trace_.config;reference_.enabled=false;captured_valid_=false;view_active_=true;
        neptun_a05::keep_markers_visible(channel_,markers_);plot.set_markers(markers_);
    }
    setup_=false;plot.settings_mode(false);visibility();
    set_status(compare?"CSV COMPARE / WHITE REF":"CSV VIEW / RF OFF");set_note("START LIVE");plot.focus();
}
__attribute__((noipa)) void M4LabView::save_measurement(){
    const bool wide=neptun_config::wide(channel_);
    if(view_active_||record_open_||live_running_||(!wide&&!captured_valid_)||(owned_&&!live_quiet_)||!neptun_config::valid_request(channel_)){
        csv_status("NO CURRENT FRAME");return;
    }
    // Explicit operator SAVE only. FA_CREATE_NEW never truncates an existing path.
    const auto parent=f_mkdir(reinterpret_cast<const TCHAR*>(u"/NEPTUN"));
    if(parent!=FR_OK&&parent!=FR_EXIST){csv_status("SD DIR ERROR");return;}
    const auto dir=f_mkdir(reinterpret_cast<const TCHAR*>(u"/NEPTUN/MEASUREMENTS"));
    if(dir!=FR_OK&&dir!=FR_EXIST){csv_status("SD DIR ERROR");return;}
    char16_t filename[]=u"/NEPTUN/MEASUREMENTS/F7_0000.csv";
    FRESULT rc=FR_EXIST;
    // Bounded collision search; every open is exclusive.
    for(unsigned attempt=0;attempt<128&&file_no_<10000u;++attempt,++file_no_){
        csv_filename(filename,file_no_);
        rc=f_open(&record_file_,reinterpret_cast<const TCHAR*>(filename),FA_WRITE|FA_CREATE_NEW);
        if(rc!=FR_EXIST)break;
    }
    if(rc!=FR_OK){csv_status(rc==FR_EXIST?"NAME LIMIT / RETRY":"SD OPEN ERROR");return;}
    csv_file_no_=file_no_;++file_no_;record_open_=true;
    if(wide){
        setup_=false;plot.settings_mode(false);visibility();measure_live();
        if(!live_running_){close_record();setup_=true;plot.settings_mode(true);setup_refresh();visibility();plot.focus();csv_status("CSV START ERROR");}
        return;
    }
    FileSink sink{&record_file_};
    const bool complete=neptun_export::encode(sink,captured_config_,captured_,captured_bins_,&captured_diag_,&calibration_);
    const bool closed=close_record();
    if(!complete||!closed){csv_status("CSV INCOMPLETE");return;}
    char label[]="SAVED F7_0000.csv";
    for(unsigned i=0;i<4;++i)label[9+i]=char(filename[24+i]);
    csv_status(label);
}

static __attribute__((noipa)) void six_digits(char* d,uint32_t n){
    if(n>999999)n=999999;
    for(int i=5;i>=0;--i){d[i]=static_cast<char>('0'+n%10u);n/=10u;}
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
    if(view_active_){
        if(!saved_trace_.compatible(c,saved_trace_.rate)){set_note("START LIVE TO EDIT RF");plot.focus();return;}
        channel_=c;markers_=m;plot.set_quick_channel(c);plot.set_markers(m);plot.focus();return;
    }
    auto ref=reference_;
    if(ref.enabled&&(neptun_config::wide(c)||!neptun_cal::valid(ref,c)))ref.enabled=false;
    if(!neptun_a05::settings_valid(c,ref,m)){
        set_note("INVALID / REF RANGE");
        if(resume&&!live_running_)measure_live();
        plot.focus();return;
    }
    const bool changed=!neptun_config::same_settings(channel_,c);
    if(changed&&live_running_){
        if(!live_quiet_){live_fault();return;}
        disable_live_radio();state_=LabState::Stopped;
    }
    channel_=c;markers_=m;reference_=ref;plot.set_markers(m);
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
            if(setup_){visibility();if(action==1)edit_setup(0,false,hz);plot.focus();}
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
    if(setup_){
        const int d=plot.take_delta();const bool edit=plot.take_edit();
        if(d)edit_setup(d,false);
        if(edit)edit_setup(0,true);
        if(!plot.keypad_active()&&settings_pending_&&chTimeNow()-settings_changed_>=MS2ST(1000)){settings_changed_=chTimeNow();flush_settings();}
        return;
    }
    if(!setup_){
        const int d=plot.take_delta();const bool edit=plot.take_edit();
        if((d||edit)&&state_!=LabState::Error){
            if(record_open_)set_note("STOP CSV FIRST");
            else if(edit){
                resume_quick_=live_running_;
                if(live_running_){stop_live();if(live_running_)return;}
                plot.keypad_begin(neptun_a05::quick_value(channel_,markers_,plot.quick_id()),(plot.quick_id()==19||plot.quick_id()==24)?2u:unsigned(neptun_a05::quick_db(plot.quick_id())));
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
