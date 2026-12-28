// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_painter.hpp"
#include "theme.hpp"
#include "ui_navigation.hpp"
#include "ui_receiver.hpp"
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
#include <new>
#include <type_traits>
// Preserve the eight exact Button imports' ELF visibility from qualified P01.
// The local derived controls otherwise emit DEFAULT references; CI 47568572100
// found only these eight HIDDEN -> DEFAULT differences (same address/size/code).
// GNU assembler marks imports, not new definitions; the original strict gate
// still verifies all main symbols, bytes, branches and reference relocations.
asm(
    ".hidden _ZN2ui6Button11on_keyboardEh\n"
    ".hidden _ZN2ui6Button13getWidgetNameERNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEE\n"
    ".hidden _ZN2ui6Button20getAccessibilityTextERNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEE\n"
    ".hidden _ZN2ui6Button5paintERNS_7PainterE\n"
    ".hidden _ZN2ui6Button6on_keyENS_8KeyEventE\n"
    ".hidden _ZN2ui6Button8on_focusEv\n"
    ".hidden _ZN2ui6Button8on_touchENS_10TouchEventE\n"
    ".hidden _ZN2ui6ButtonC2ENS_4RectENSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEEb\n"
);
static_assert(CH_DBG_ENABLED,"fail-stop must not compile out");
namespace ui::external_app::neptun_ui_lab {
// NEPTUN DARK palette, exact colors synchronized from HLOG common blob
// 46a4cb88ccf00538915d415bf4dc9994e381b030; local copy avoids cross-lane dependencies.
namespace pal {
constexpr Color bg=Color::RGB(0x000000), panel=Color::RGB(0x18212B),
                primary=Color::RGB(0xF0F0F0), muted=Color::RGB(0xA0A8B0),
                accent=Color::RGB(0x55D6ED), time=Color::RGB(0xFFD54F),
                success=Color::RGB(0x65DC85), selection=Color::RGB(0x23466A),
                warning=Color::RGB(0xFFAB40), danger=Color::RGB(0xF05252), divider=Color::RGB(0x344352);
static const Style header_style[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.header_style"))) = {
 {ui::font::fixed_5x8,bg,muted},{ui::font::fixed_5x8,bg,time},
 {ui::font::fixed_5x8,bg,danger},{ui::font::fixed_5x8,bg,success},
 {ui::font::fixed_5x8,bg,accent}};
static const Style button_style __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.button_style")))={ui::font::fixed_5x8,panel,time};
static const Style quick_style[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.quick_style"))) = {
 {ui::font::fixed_5x8,bg,accent},{ui::font::fixed_5x8,selection,accent},
 {ui::font::fixed_5x8,bg,primary},{ui::font::fixed_5x8,selection,time}};

}
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "channel_config.hpp"
#include "config_wire.hpp"
#include "measurement.hpp"
#include "csv_wire.hpp"
#include "native_ui.hpp"
#include "native_setup_cursor.hpp"
#include "manual_cal.hpp"
#include "waterfall_history.hpp"

// Candidate-local interprocedural optimization probes. The default retains
// the historically qualified noipa barriers. All variants retain noinline
// and noclone when enabled, and are measured with the pinned compiler.
#if defined(NEPTUN_F10E_IPA_UI)
#define F10E_UI_ATTR __attribute__((noinline,noclone))
#else
#define F10E_UI_ATTR __attribute__((noipa))
#endif
#if defined(NEPTUN_F10E_IPA_STORAGE)
#define F10E_STORAGE_ATTR __attribute__((noinline,noclone))
#else
#define F10E_STORAGE_ATTR __attribute__((noipa))
#endif
// Actual live receiver states; historical P06 lab remains in its original source.
enum class LabState { Cold, Live, Error, Stopped };
// Explicit pointer + length prevents out-of-section string_view constructors.
static F10E_UI_ATTR std::string_view local_view(const char* s){
    return {s,std::strlen(s)};
}
// One shared literal-to-view conversion rather than repeated call-site code.
static F10E_UI_ATTR void text_literal(Text& t,const char* s){
    t.set(local_view(s));
}
static F10E_UI_ATTR void draw_literal(Painter& p,Point pt,const Style& style,const char* s){
    p.draw_string(pt,style,local_view(s));
}
static F10E_UI_ATTR void fill_rect(Painter& p,int x,int y,int w,int h,Color color){
    p.fill_rectangle(Rect{x,y,w,h},color);
}
static F10E_UI_ATTR void draw_text(Painter& p,int x,int y,const Style& st,const char* s,unsigned n){
    p.draw_string(Point{x,y},st,std::string_view{s,n});
}
// Raw cache and record writes use one direct checked FatFs primitive.
static F10E_STORAGE_ATTR bool write_exact(FIL* file,const void* data,unsigned size){
    UINT written=0;
    return f_write(file,data,size,&written)==FR_OK&&written==size;
}
// FatFs may bypass its aligned sector cache for writes of at least one
// complete sector, after consuming a short prefix from the caller's buffer.
// The pinned SDK does not bounce an unaligned direct write. Keep every
// formatted-file write below one sector, regardless of file offset.
struct FileSink {
    FIL* file;
    char* buffer;
    unsigned used{0};
    static constexpr unsigned limit=511;
    F10E_STORAGE_ATTR bool write(const char* data,unsigned size){
        while(size>limit){
            if(!write_exact(file,data,limit))return false;
            data+=limit;size-=limit;
        }
        return !size||write_exact(file,data,size);
    }
    F10E_STORAGE_ATTR bool flush(){
        if(!used)return true;
        const bool ok=write(buffer,used);used=0;return ok;
    }
    F10E_STORAGE_ATTR bool operator()(const char* data,unsigned size){
        if(size>limit)return flush()&&write(data,size);
        if(size>limit-used&&!flush())return false;
        std::memcpy(buffer+used,data,size);used+=size;return true;
    }
};
// The stock SDK retains absolute Hz. All owned RF geometry is native kHz.
static int64_t sdk_hz(const neptun_khz::Tile& t){return int64_t(t.center2)*500;}
static __attribute__((noipa)) void accumulate_delta(int& target,int delta){
    delta=delta>32?32:delta< -32?-32:delta;
    const int sum=target+delta;target=sum>32?32:sum< -32?-32:sum;
}
static __attribute__((noipa)) void copy_view(neptun_config::Channel& to,neptun_a05::Markers& tm,const neptun_config::Channel& from,const neptun_a05::Markers& fm){to=from;tm=fm;}
class SpectrumPlot final:public Widget {
public:
    __attribute__((noipa)) SpectrumPlot(){set_parent_rect({4,0,232,276});set_focusable(true);}
    __attribute__((noipa)) void set_channel(const neptun_config::Channel& c){clear_history_if_geometry(c);channel_=c;view_rate_=0;if(ref_trace_&&!ref_trace_->view_matches(c))reference_trace(nullptr);clear();}
    __attribute__((noipa)) void reference_trace(const neptun_a05::SavedTrace* p,unsigned n=0,bool static_open=false){
        if(!p&&!ref_trace_)return;
        archive_flag(2,p&&static_open);
        if(p)waiting_=false;ref_trace_=p;ref_number_=n;reference_dirty_=true;set_dirty();
    }
    bool has_reference()const{return ref_trace_!=nullptr;}
    neptun_a05::ManualCal manual_cal{};
    bool restore_hold(const neptun_a05::SavedTrace& saved,const neptun_config::Channel& view){
        if(!saved.valid||!trace_.configure(saved.grid,render_.columns))return false;
        waiting_=false;clear_history_if_geometry(view);channel_=view;view_rate_=saved.rate;
        for(unsigned i=0;i<live_width;++i){if(saved.level[i]!=255){render_.columns[i].key=saved.key[i];render_.columns[i].generation=1;render_.columns[i].level=saved.level[i];render_.columns[i].valid=true;}}
        live_changed();return true;
    }
    static constexpr unsigned live_width=neptun_khz::columns; // logical data columns
    neptun_khz::Trace& trace(){return trace_;}
    bool configure_trace(const neptun_khz::Grid& g){
        waterfall_.new_epoch();archive_flag(2,false);live_changed();return trace_.configure(g,render_.columns)&&trace_.begin_pass();
    }
    __attribute__((noipa)) void live_changed(){spectrum_dirty_=true;peak_state_=0;set_dirty();}
    __attribute__((noipa)) bool spectrum_peak(neptun_khz::Peak& p){
        if(!peak_state_)peak_state_=trace_.peak(cached_peak_)?2u:1u;
        if(peak_state_!=2)return false;
        p=cached_peak_;return true;
    }
    void on_hide() override {release_band();}
    __attribute__((noipa)) void invalidate(){render_valid_=false;set_dirty();}
    F10E_UI_ATTR void message(unsigned slot,std::string_view v){
        // Routine status is not a permanent screen row. Actual faults, CSV
        // progress and calibrated reference values remain visible.
        char* p=render_.messages[slot];const unsigned n=v.size()>29?29:unsigned(v.size());
        if(!p[n]&&(!n||std::memcmp(p,v.data(),n)==0))return;
        if(n)std::memcpy(p,v.data(),n);
        p[n]=0;set_dirty();
    }
    __attribute__((noipa)) void keypad_begin(){release_band();keypad_=true;keypad_action_=0;keypad_value_=-1;}
    __attribute__((noipa)) void keypad_result(unsigned action,int32_t value){keypad_action_=action;keypad_value_=value;}
    __attribute__((noipa)) void keypad_end(){keypad_=false;keypad_action_=0;invalidate();}
    unsigned display_depth() const{return display_depth_;}
    F10E_UI_ATTR void set_depth(unsigned value){if(value!=display_depth_){display_depth_=value;spectrum_dirty_=true;invalidate();}}
    bool keypad_active() const{return keypad_;}
    unsigned keypad_action() const{return keypad_action_;}
    int32_t keypad_hz() const{return keypad_value_;}
    unsigned quick_id() const{return neptun_a05::visible_quick_field(quick_index_,markers_);}
    unsigned take_column(){const unsigned v=quick_column_;quick_column_=255;return v;}
    int take_delta(){const int d=quick_delta_;quick_delta_=0;return d;}
    bool take_edit(){const bool v=quick_edit_;quick_edit_=false;return v;}
    __attribute__((noipa)) void clear_quick(){quick_delta_=0;quick_edit_=false;quick_column_=255;}
    F10E_UI_ATTR void set_quick_channel(const neptun_config::Channel& c){clear_history_if_geometry(c);if(channel_.depth!=c.depth)spectrum_dirty_=true;channel_=c;set_dirty();}
    bool on_touch(const TouchEvent e) override {
        if(keypad_)return false;
        {
            const auto r=screen_rect();
            const int x=e.point.x()-r.left(),y=e.point.y()-r.top();
            const unsigned hit=neptun_a05::quick_hit(x,y);
            if(e.type==TouchEvent::Type::Start){
                if(quick_touch_<12)return true;
                quick_touch_=hit;quick_armed_=hit<12;
                if(quick_armed_){clear_quick();quick_index_=hit;focus();set_dirty();return true;}
                const auto id=quick_id();
                if((id==17||id==18)&&render_valid_&&x>0&&x<231&&e.point.y()>=last_top_&&e.point.y()<r.bottom()-34){
                    clear_quick();quick_column_=neptun_a05::data_column(unsigned(x-1));focus();return true;
                }
                return false;
            }
            if(e.type==TouchEvent::Type::Move&&quick_touch_<12)quick_armed_=hit==quick_touch_;
            if(e.type==TouchEvent::Type::End&&quick_touch_<12){
                quick_edit_=quick_armed_;quick_touch_=12;quick_armed_=false;return true;
            }
            return quick_touch_<12;
        }
    }
    bool on_key(const KeyEvent e) override {
        if(keypad_)return false;
        {
            if(e==KeyEvent::Select){quick_edit_=true;return true;}
            if(e==KeyEvent::Left||e==KeyEvent::Right||e==KeyEvent::Up||e==KeyEvent::Down){
                clear_quick();
                if(e==KeyEvent::Up||e==KeyEvent::Down)quick_index_=(quick_index_+(quick_index_%6u<3u?3u:9u))%12u;
                else quick_index_=(quick_index_+(e==KeyEvent::Left?11u:1u))%12u;
                set_dirty();return true;
            }
            return false;
        }
    }
    bool on_encoder(const EncoderEvent e) override {
        if(keypad_)return false;
        accumulate_delta(quick_delta_,e);
        return true;
    }
    F10E_UI_ATTR void set_markers(const neptun_a05::Markers& v){markers_=v;set_dirty();}
    F10E_UI_ATTR void clear(){
        waiting_=false;trace_.freeze();
        for(auto& c:render_.columns)c.valid=false;
        live_changed();
    }
    __attribute__((noipa)) void wait_for_data(){waiting_=render_valid_;set_dirty();}
    __attribute__((noipa)) void data_ready(){
        live_changed();
        if(waiting_){neptun_khz::Peak p{};if(trace_.complete()||spectrum_peak(p))waiting_=false;}
    }
    __attribute__((noipa)) void fail_wait(){if(waiting_)clear();}
    // Presentation mode is independent from the stored frames and viewport.
    __attribute__((noipa)) void clear_history_if_geometry(const neptun_config::Channel& c){
        if(c.start_khz!=channel_.start_khz||c.stop_khz!=channel_.stop_khz){release_band();waterfall_.clear();}
    }
    void next_view(){if(archive_flags_&2u)return;waterfall_.next_view();reset_screen();}
    __attribute__((noipa)) void archive_flag(unsigned bit,bool on){
        const unsigned flags=(archive_flags_&~bit)|(on?bit:0u);
        if(flags!=archive_flags_){archive_flags_=flags;reset_screen();}
    }
    __attribute__((noipa)) void reset_screen(){release_band();set_dirty();}
    bool waterfall_classic()const{return waterfall_.classic();}
    void toggle_waterfall_palette(){waterfall_.toggle_palette();reset_screen();}
    __attribute__((always_inline)) void waterfall_frame(){
        if(trace_.complete()){
            uint32_t* timestamps=nullptr;
            if(waterfall_.mode()==1&&!(archive_flags_&2u)){ensure_history();timestamps=render_.display.history.pending_ticks;}
            waterfall_.push(render_.columns,trace_.generation(),chTimeNow(),timestamps);
        }
    }
    void ensure_history(){
        if(!history_active_){new(static_cast<void*>(&render_.display.history)) HistoryRows;history_active_=true;}
    }
    bool owns_band()const{return write_y_!=255;}
    __attribute__((noipa)) void release_band(){
        write_y_=255;time_count_=0;time_step_=0;waterfall_.discard();render_valid_=false;
    }
    static __attribute__((noipa)) void draw_seam(Painter& p,int x,int y,Color ink){
        fill_rect(p,x,y,1,neptun_a05::WaterfallHistory::row_height,ink);
    }
    static __attribute__((noipa)) void write_pixels(int x,int y,unsigned w,unsigned h,const Color* pixels,unsigned repeat=1){
        auto& lcd=portapack::display;
        lcd.start_pixels(Rect{x,y,int(w),int(h)});
        const unsigned n=(repeat==2u?w:w*h);for(;repeat;--repeat)lcd.stream_pixels(pixels,n);
    }
    // Only every ninth physical row carries either marker. Its two
    // identical raster lines allow complementary one-pixel dash phases.
    // The unmarked history remains exclusively in GRAM and is never touched.
    static constexpr unsigned marker_stride=9, marker_rows=(92+marker_stride-1)/marker_stride;
    F10E_UI_ATTR void restore_waterfall_marker(int x,int top,unsigned col,unsigned m1,unsigned m2,const Color* lut){
        if(col>=live_width)return;
        for(unsigned row=0,slot=0;row<92;row+=marker_stride,++slot){
            Color c=row<time_count_?lut[neptun_a05::WaterfallHistory::sample(render_.display.history.rows[slot],col)]:pal::bg;
            Color pixels[2]={col==m1?pal::success:c,col==m2?pal::success:c};
            write_pixels(x+int(neptun_a05::screen_begin(col)),top+int(row*2u),1,2,pixels);
        }
    }
    __attribute__((noipa)) void paint_waterfall(Painter& p,int x,int top,int h,bool full,unsigned m1,unsigned m2){
        using W=neptun_a05::WaterfallHistory;
        if(h>128)ensure_history();
        if(!owns_band()){
            write_y_=h-W::row_height;full=true;
        }
        // Non-destructive frequency ticks at the fixed upper edge. Unlike
        // painted vertical lines, moving a marker cannot corrupt GRAM history.
        if(full||m1!=last_m1_||m2!=last_m2_){
            // Build one contiguous edge strip and reuse for both edges.
            auto* pixels=render_.column_buf;
            for(unsigned i=0;i<230;++i)pixels[i]=pal::divider;
            if(h>128)for(unsigned t=0;t<230;t+=46)pixels[t]=pal::muted;
            if(h<=128)for(unsigned m:{m1,m2})if(m<live_width)pixels[neptun_a05::screen_begin(m)]=pal::success;
            write_pixels(x,top-1,230,1,pixels);
            if(h>128){write_pixels(x,top+h,230,1,pixels);}
        }
        static const Color colors[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.waterfall_colors"))) = {
            pal::bg,Color::RGB(0x101B29),Color::RGB(0x16263A),Color::RGB(0x1C3049),Color::RGB(0x23405D),
            pal::selection,Color::RGB(0x285B7E),Color::RGB(0x326D91),Color::RGB(0x377EA3),Color::RGB(0x4295B7),
            Color::RGB(0x48ADC7),Color::RGB(0x50BED7),pal::accent,Color::RGB(0x92DEEB),
            Color::RGB(0xBEE8ED),pal::primary
        };
        static const Color classic[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.waterfall_classic")))={
            pal::bg,Color::RGB(0x081838),Color::RGB(0x103070),Color::RGB(0x1248A0),Color::RGB(0x0068D0),
            Color::RGB(0x0097D8),Color::RGB(0x00BEB5),Color::RGB(0x00AA62),Color::RGB(0x16CD37),
            Color::RGB(0x75DD00),Color::RGB(0xC7E000),Color::RGB(0xFFF000),Color::RGB(0xFFB800),
            Color::RGB(0xFF7300),Color::RGB(0xFF3000),Color::RGB(0xF00020)
        };
        const Color* lut=waterfall_.classic()?classic:colors;
        if(h>128&&(full||m1!=last_m1_||m2!=last_m2_)){
            // Only affected columns are restored from exact 4-bit row bytes.
            const unsigned cols[]={last_m1_,last_m2_,m1,m2};
            for(unsigned col:cols)restore_waterfall_marker(x,top,col,m1,m2,lut);
        }
        // Physical cyclic rows. The right border denotes newest row, not data.
        const auto* line=waterfall_.line();if(!line)return;
        const int edge=x+int(neptun_a05::screen_width);
        unsigned last=write_y_;
        const Color border=h>128?pal::divider:pal::bg;
        const unsigned prior_row=time_count_?last/2:0;
        if(h<=128)draw_seam(p,edge,top+int(last),border);
        do{
            last+=W::row_height;if(last>=unsigned(h))last=0;
            const unsigned slot=last/(2u*marker_stride);const bool marked=h>128&&last==slot*(2u*marker_stride);
            if(h>128){
                render_.display.history.ticks[last/2]=waterfall_.ticks(render_.display.history.pending_ticks);
                if(marked)std::memcpy(render_.display.history.rows[slot],line,W::stride);
                if(time_count_<92)++time_count_;
            }
            for(unsigned px=0;px<neptun_a05::screen_width;++px)
                render_.column_buf[px]=lut[W::sample(line,neptun_a05::data_column(px))];
            write_pixels(x,top+int(last),neptun_a05::screen_width,W::row_height,render_.column_buf,W::row_height);
            if(marked){
                if(m1<live_width)fill_rect(p,x+int(neptun_a05::screen_begin(m1)),top+int(last),1,1,pal::success);
                if(m2<live_width)fill_rect(p,x+int(neptun_a05::screen_begin(m2)),top+int(last)+1,1,1,pal::success);
            }
            waterfall_.painted();
        }while((line=waterfall_.line()));
        write_y_=last;
        if(h>128)paint_time(p,edge,top,prior_row);else draw_seam(p,edge,top+int(last),pal::time);
    }
    // The 1 kHz RTOS timestamp belongs to each completed row; no scan-rate
    // estimate is used. Chronology follows the physical ring, not screen top.
    F10E_UI_ATTR void paint_time(Painter& p,int edge,int top,unsigned first){
        const unsigned newest=write_y_/2;
        unsigned oldest=newest+93u-time_count_;if(oldest>=92u)oldest-=92u;
        uint32_t step=0;
        const uint32_t span=render_.display.history.ticks[newest]-render_.display.history.ticks[oldest],want=span/5u;
        if(time_count_>1&&span&&span<=600000u){
            step=1;while(step<want)step*=10u;
            if(step>1&&step/5u>=want)step/=5u;
            else if(step>1&&step/2u>=want)step/=2u;
        }
        if(time_step_!=step){
            time_step_=step;first=oldest;
            time_origin_=render_.display.history.ticks[oldest];
            fill_rect(p,edge,top,1,184,pal::divider);
        }else if(time_count_==92u)draw_seam(p,edge,top+int(oldest*2u),pal::divider);
        // A tick at an actual row means that its sample interval crossed a
        // time boundary. The retained predecessor is required.
        for(unsigned i=first;i!=newest;){
            const unsigned j=i?i-1u:91u;
            const bool mark=i!=oldest&&step&&(render_.display.history.ticks[i]-time_origin_)/step!=(render_.display.history.ticks[j]-time_origin_)/step;
            draw_seam(p,edge,top+int(i*2u),mark?pal::danger:pal::divider);
            if(++i==92u)i=0;
        }
        draw_seam(p,edge,top+int(newest*2u),pal::time);
    }
    struct HeaderPaint {Painter& painter;int x,y;bool full;};
    enum Ink:uint8_t { Info,Marker,Error,Scale,Csv };
    F10E_UI_ATTR void cached_line(const HeaderPaint& hp,unsigned slot,std::string_view value,Ink ink=Info){
        const Style& st=pal::header_style[ink];
        constexpr unsigned n=46;
        char* line=render_.text_cache[slot];
        bool changed=hp.full|(unsigned(ink)!=text_ink_[slot]);
        for(unsigned i=0;i<n;++i){const char c=i<value.size()?value[i]:' ';if(line[i]!=c)changed=true;line[i]=c;}
        if(!changed)return;
        text_ink_[slot]=ink;
        draw_text(hp.painter,hp.x,hp.y+16+int(slot)*8,st,line,n);
    }
    // UI-only fields have bounded extents: signed scalar <=3 digits (+sign), level=8 bytes.
    static F10E_UI_ATTR char* append_integer(char* out,int value){
        const unsigned mag=unsigned(value<0?-value:value);
        if(value<0)*out++='-';
        const unsigned n=mag>=100u?3u:mag>=10u?2u:1u;
        neptun_mk::fixed_decimal(out,n,mag);return out+n;
    }
    static F10E_UI_ATTR char* append_db_delta(char* out,int value){
        out=append_integer(out,value);*out++='d';*out++='B';return out;
    }
    F10E_UI_ATTR char* append_level(char* out,unsigned level){
        // Exact existing raw and ManualCal display semantics, including censored 0/80.
        const bool cal=manual_cal.enabled()&&level&&level<80;
        const int value=int(level)-80+(cal?int(manual_cal.offset):0);
        const unsigned mag=unsigned(value<0?-value:value);
        const unsigned from=cal?1u:2u;
        out[0]=cal?(value<0?'-':'+'):(level==0||level==80?'~':' ');
        if(!cal)out[1]=mag?'-':' ';
        neptun_mk::fixed_decimal(out+from,4u-from,mag);
        if(!cal&&mag<10u)out[2]=' ';
        std::memcpy(out+4,cal?"dBm~":"dBFS",4);return out+8;
    }
    F10E_UI_ATTR void draw_scale(const HeaderPaint& hp,unsigned span,unsigned depth,unsigned h){
        char axis[46];std::memset(axis,' ',sizeof(axis));
        char value[24];unsigned n=neptun_a05::display_frequency(span*2u,value);
        std::memcpy(value+n,"/div",4);n+=4;
        if(h){std::memcpy(value+n," 00dB/div",9);neptun_mk::fixed_decimal(value+n+1,2,depth*46u/(h-1u));n+=9;}
        else {char* out=value+n;*out++=' ';if(time_step_){out=append_integer(out,time_step_>=1000u?time_step_/1000u:time_step_);if(time_step_<1000u)*out++='m';*out++='s';}else{*out++='-';*out++='-';*out++='s';}
            std::memcpy(out,"/div",4);n=unsigned(out-value)+4u;}
        const unsigned start=46u-n;
        const char* speed=render_.messages[2][0]?render_.messages[2]:"SWT -- RATE --";
        unsigned i=0;for(;i+1u<start&&speed[i];++i)axis[i]=speed[i];
        std::memcpy(axis+start,value,n);
        cached_line(hp,4,std::string_view{axis,sizeof(axis)},Scale);
    }
    F10E_UI_ATTR char* cursor_delta(char* out){
        const int d=int(neptun_khz::cursor_100hz(channel_,markers_,1))-int(neptun_khz::cursor_100hz(channel_,markers_,0));
        std::memcpy(out,"Delta M1-M2=",12);out+=12;if(d<0)*out++='-';
        out+=neptun_a05::display_frequency(unsigned(d<0?-d:d),out);*out++=' ';return out;
    }
    F10E_UI_ATTR void quick_text(const HeaderPaint& hp,unsigned ordinal,unsigned selected_ordinal){
        const int cell_x=hp.x-1+int(neptun_a05::quick_x(ordinal)),y=hp.y+int(neptun_a05::quick_y(ordinal));
        Painter& p=hp.painter;
        const unsigned id=neptun_a05::quick_fields[ordinal];
        const bool cursor=ordinal==6||ordinal==9,base=ordinal==5;
        const int32_t hz=base?manual_cal.corrected(-int(display_depth_)):cursor?int32_t(neptun_khz::cursor_100hz(channel_,markers_,id-17)):neptun_a05::quick_value(channel_,markers_,id);
        const bool selected=ordinal==selected_ordinal;
        const bool old_selected=ordinal==quick_selected_;
        if(!hp.full&&render_.quick_cache[ordinal]==hz&&selected==old_selected)return;
        render_.quick_cache[ordinal]=hz;
        const char* name=neptun_a05::quick_labels+neptun_a05::quick_offsets[ordinal];
        const Color bg=selected?pal::selection:pal::bg;
        const int ty=y+(ordinal<6?0:4);
        const Style& label=pal::quick_style[selected];
        const Style& value=pal::quick_style[2u+unsigned(selected)];
        const auto title=local_view(name);
        char digits[11];unsigned n,units=0;
        if(ordinal<5||cursor){n=neptun_a05::display_frequency(cursor?unsigned(hz):unsigned(hz)*5u,digits,id==9);units=3;}
        else{
            const int value=base?hz:(id==19||id==24?-hz:hz)/int(neptun_khz::keypad_scale);
            char* end=append_integer(digits,value);
            if(base){const bool calibrated=manual_cal.enabled();units=calibrated?3u:4u;std::memcpy(end,calibrated?"dBm":"dBFS",units);end+=units;}
            n=unsigned(end-digits);
        }
        const int width=neptun_a05::quick_width(ordinal);
        const int free=width-int(title.size()+n)*5;
        const int col=ordinal%3u;
        const int x=cell_x+(col==2?free:col==1?free/2:0);
        fill_rect(p,cell_x,y,width,int(neptun_a05::quick_height(ordinal)),bg);
        draw_text(p,x,ty,label,title.data(),title.size());
        const int end=x+int(title.size())*5;
        draw_text(p,end,ty,value,digits,n-units);
        if(units)draw_text(p,end+int(n-units)*5,ty,label,digits+n-units,units);
    }
#if defined(NEPTUN_F10F_GRAPH_CONTEXT)
    struct GraphPaint {int x,top,h;unsigned depth,ap,m1,m2,horizontal,horizontal2,peak_col,peak_top;bool full;};
    __attribute__((noipa)) void draw_graph(const GraphPaint& g){
        const int x=g.x,top=g.top,h=g.h;
        const unsigned depth=g.depth,ap=g.ap,m1=g.m1,m2=g.m2,horizontal=g.horizontal,horizontal2=g.horizontal2;
        const unsigned peak_col=g.peak_col,peak_top=g.peak_top;
        const bool full=g.full;
        static const Color ink[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.plot_ink")))={pal::bg,pal::divider,Color::RGB(0xB892FF),pal::accent,pal::danger,pal::time,pal::success,pal::success,pal::time};
        const uint32_t base_flags=(horizontal<<8)|(horizontal2<<16),old_flags=(last_horizontal_<<8)|(last_horizontal2_<<16);
        for(unsigned col=0;col<live_width;++col){
            const unsigned vertical=col==ap?3u:col==m1?1u:col==m2?2u:0u;
            const unsigned prior_vertical=col==last_ap_?3u:col==last_m1_?1u:col==last_m2_?2u:0u;
            const unsigned tick=col==peak_col?peak_top:neptun_a05::no_row;
            const unsigned prior_tick=col==last_peak_col_?last_peak_top_:neptun_a05::no_row;
            const uint32_t flags=base_flags|unsigned(vertical)|(tick<<24);
            auto dirty=neptun_a05::dirty_compact(render_.display.graph.old_runs[col],render_.display.graph.next_runs[col],unsigned(h),full,old_flags|unsigned(prior_vertical)|(prior_tick<<24),flags);
            if(full||reference_dirty_){
                auto& before=render_.display.graph.old_ref_runs[col];const auto& after=render_.display.graph.ref_runs[col];
                if(!full)neptun_a05::dirty_runs(dirty,before,after);before=after;
            }
            if(dirty.lo>=unsigned(h))continue;
            if(dirty.hi>=unsigned(h))dirty.hi=uint8_t(h-1);
            neptun_a05::paint_column_compact(render_.column_buf,ink,dirty,render_.display.graph.next_runs[col],ref_trace_?&render_.display.graph.ref_runs[col]:nullptr,
                unsigned(h),flags|(neptun_a05::vertical_grid(col)?4u:0u)|((col&1u)<<3)|((col&4u)?16u:0u));
            const unsigned count=unsigned(dirty.hi)-dirty.lo+1u;
            for(unsigned px=neptun_a05::screen_begin(col);px<neptun_a05::screen_begin(col+1);++px){
                write_pixels(x+int(px),top+int(dirty.lo),1,count,render_.column_buf+dirty.lo);
            }
            render_.display.graph.old_runs[col]=render_.display.graph.next_runs[col];
        }
        last_ap_=ap;last_horizontal2_=horizontal2;last_m1_=m1;last_m2_=m2;last_peak_col_=peak_col;last_peak_top_=peak_top;last_horizontal_=horizontal;
    }
#endif
    void paint_live(Painter& p,const Rect& r){
        if(r.width()!=232||r.height()!=276){release_band();return;}
        const int ox=r.left(),oy=r.top();
        const bool rx_fault=neptun_a05::rx_fault_message(render_.messages[0]);
        const bool m_delta=(markers_.mode&6)==6,h_delta=(markers_.mode&24)==24;
        const int x=ox+1,top=oy+58,total=184;
        const unsigned view=(archive_flags_&2u)?0u:waterfall_.mode();
        // Fixed graph geometry: all three marker rows are reserved at every mode.
        static_assert(neptun_a05::plot_max_height>=184);
        const int h=view==2?61:total;
        const int wf_top=view==1?top:top+h+1,wf_h=view==1?h:total-h-1;
        // Stock dirty parent has already erased the app GRAM. Reset the
        // screen-only band on that full repaint, never a normal live update.
        const bool parent_dirty=parent()&&parent()->dirty();
        const bool moved=last_top_!=top||last_h_!=h||last_x_!=x;
        if(owns_band()&&(parent_dirty||!view||moved))release_band();
        const unsigned depth=display_depth_;
        const bool layout_changed=!render_valid_||moved;
        const bool full=layout_changed||parent_dirty;
        if(layout_changed&&!owns_band())p.fill_rectangle(r,pal::bg);
        const HeaderPaint hp{p,ox+1,oy,full};
        if(waiting_&&!full&&!rx_fault){
            const char* note=render_.messages[1][0]?render_.messages[1]:"OLD TRACE / WAIT";
            cached_line(hp,0,local_view(note),Csv);
            cached_line(hp,1,"",Error);
            cached_line(hp,2,"",Scale);
            cached_line(hp,3,"",Marker);
            return;
        }
        if(full)waiting_=false;
        const unsigned selected_ordinal=has_focus()?quick_index_:255u;
        for(unsigned i=0;i<12;++i)quick_text(hp,i,selected_ordinal);
        quick_selected_=selected_ordinal;
        neptun_khz::Peak peaks[3]{};
        const auto& first=peaks[1];const auto& second=peaks[2];
        const uint32_t lo=channel_.start_khz,hi=channel_.stop_khz;
        const uint32_t rate=view_rate_?view_rate_:neptun_config::sample_rate(channel_);
        const unsigned mode=markers_.mode;
        const bool live_data=spectrum_peak(peaks[0]);
        // Use one source for both cursor levels; never subtract a saved point
        // from a live one just because a live column is absent.
        const auto* saved=!live_data&&ref_trace_?ref_trace_:nullptr;
        const bool have_ap=(mode&1)&&(live_data||(saved&&neptun_a05::saved_peak(*saved,peaks[0])));
        unsigned marker_cols[2]={255,255},have=have_ap?1u:0u;
        for(unsigned i=0;i<2;++i){
            const unsigned bit=2u<<i;if(!(mode&bit))continue;
            marker_cols[i]=neptun_khz::screen_marker(channel_,markers_,i);
            if(neptun_a05::screen_read(render_.columns,saved,marker_cols[i],peaks[i+1]))have|=bit;
        }
        const bool headline_available=have_ap&&!rx_fault;
        const char provenance=saved?'R':(!view_rate_&&neptun_config::wide(channel_)&&!trace_.complete())?'*':' ';
        // 10+10+1+8+2=31 AP; 12+1+10+1+5+2=31 M delta; H delta=17.
        // A display_frequency writes at most 10 chars, scalar/delta at most 4/6.
        constexpr unsigned marker_chars=46;
        static_assert(10u+10u+1u+8u+2u<=marker_chars&&12u+1u+10u+1u+6u+2u<=marker_chars&&12u+6u<=marker_chars);
        char row[marker_chars];char* end=row;
        if(mode&1){
            std::memcpy(end,"AUTO PEAK ",10);end+=10;
            if(headline_available){
                end+=neptun_a05::display_frequency(10u*uint32_t(neptun_khz::label_khz(saved?saved->grid:trace_.geometry(),peaks[0].sample.key)),end);
                *end++=' ';end=append_level(end,peaks[0].sample.level);
                if(provenance!=' '){*end++=' ';*end++=provenance;}
            }else{std::memcpy(end,"NO DATA",7);end+=7;}
        }
        cached_line(hp,1,std::string_view{row,unsigned(end-row)},Error);
        if(full&&(view!=1||!owns_band()))p.draw_rectangle(Rect{x-1,top-1,int(neptun_a05::screen_width+2u),h+2},pal::divider);
        const unsigned ap=have_ap?peaks[0].column:neptun_a05::no_row;
        const unsigned m1=marker_cols[0],m2=marker_cols[1];
        const unsigned horizontal=(markers_.mode&8)&&markers_.level>=-int(depth)?neptun_a05::plot_y(unsigned(80+markers_.level),depth,unsigned(h)):neptun_a05::no_row;
        const unsigned horizontal2=(markers_.mode&16)&&markers_.level2>=-int(depth)?neptun_a05::plot_y(unsigned(80+markers_.level2),depth,unsigned(h)):neptun_a05::no_row;
        const char* status=rx_fault?render_.messages[0]:render_.messages[1][0]?render_.messages[1]:render_.messages[0][0]?render_.messages[0]:nullptr;
        char ref_label[]="REF K8_0000.csv RF DIFF";
        if(ref_trace_){neptun_mk::fixed_decimal(ref_label+7,4,ref_number_);if(ref_trace_->same_rf(channel_,rate))ref_label[15]=0;}
        const char* info=status?status:ref_trace_?ref_label:"";
        cached_line(hp,0,local_view(info),rx_fault?Error:Csv);
        end=row;
        if(m_delta){
            end=cursor_delta(end);
            if(!rx_fault&&(have&6)==6&&first.sample.generation==second.sample.generation&&first.sample.level&&first.sample.level<80&&second.sample.level&&second.sample.level<80){
                end=append_db_delta(end,int(second.sample.level)-int(first.sample.level));
            }else{std::memcpy(end,"--dB",4);end+=4;}
        }else if(mode&6){
            const unsigned show=mode&2?1u:2u;
            std::memcpy(end,show==1?"M1:":"M2:",3);end+=3;
            end+=neptun_a05::display_frequency(neptun_khz::cursor_100hz(channel_,markers_,show-1),end);*end++=' ';
            if(!rx_fault&&(have&(1u<<show))){
                end=append_level(end,peaks[show].sample.level);
            }else{std::memcpy(end,"NO DATA",7);end+=7;}
        }
        if((mode&6)&&provenance!=' '){*end++=' ';*end++=provenance;}
        cached_line(hp,2,std::string_view{row,unsigned(end-row)},Scale);
        end=row;
        if(h_delta){std::memcpy(end,"Delta H1-H2=",12);end+=12;end=append_db_delta(end,int(markers_.level2)-markers_.level);}
        cached_line(hp,3,std::string_view{row,unsigned(end-row)},Marker);
        if(view)paint_waterfall(p,x,wf_top,wf_h,full,m1,m2);
        draw_scale(hp,hi-lo,depth,view==1?0u:unsigned(h));
        if(view==1){last_m1_=m1;last_m2_=m2;}
        else {
        if(history_active_){
            new(static_cast<void*>(&render_.display.graph)) GraphRuns{};
            history_active_=false;
        }
        if(full||spectrum_dirty_){neptun_a05::raster_columns(trace_.geometry(),render_.columns,render_.display.graph.next_runs,depth,unsigned(h),lo,hi);spectrum_dirty_=false;}
        const bool redraw_graph=full;
        if(full||reference_dirty_){
            if(ref_trace_)neptun_a05::saved_runs(*ref_trace_,render_.display.graph.ref_runs,depth,unsigned(h));
            else for(auto& run:render_.display.graph.ref_runs)run.reset();
        }
        const unsigned peak_col=headline_available?unsigned(peaks[0].column):neptun_a05::no_row;
        const unsigned py=headline_available?neptun_a05::plot_y(peaks[0].sample.level,depth,unsigned(h)):0;
        const unsigned peak_top=py>6?py-6:0;
#if defined(NEPTUN_F10F_GRAPH_CONTEXT)
        const GraphPaint g{x,top,h,depth,ap,m1,m2,horizontal,horizontal2,peak_col,peak_top,redraw_graph};
        draw_graph(g);
#else
        static const Color ink[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.plot_ink")))={pal::bg,pal::divider,Color::RGB(0xB892FF),pal::accent,pal::danger,pal::time,pal::success,pal::success,pal::time};
        const uint32_t base_flags=(horizontal<<8)|(horizontal2<<16),old_flags=(last_horizontal_<<8)|(last_horizontal2_<<16);
        for(unsigned col=0;col<live_width;++col){
            const unsigned vertical=col==ap?3u:col==m1?1u:col==m2?2u:0u;
            const unsigned prior_vertical=col==last_ap_?3u:col==last_m1_?1u:col==last_m2_?2u:0u;
            const unsigned tick=col==peak_col?peak_top:neptun_a05::no_row;
            const unsigned prior_tick=col==last_peak_col_?last_peak_top_:neptun_a05::no_row;
            const uint32_t flags=base_flags|unsigned(vertical)|(tick<<24);
            auto dirty=neptun_a05::dirty_compact(render_.display.graph.old_runs[col],render_.display.graph.next_runs[col],unsigned(h),redraw_graph,old_flags|unsigned(prior_vertical)|(prior_tick<<24),flags);
            if(full||reference_dirty_){
                auto& before=render_.display.graph.old_ref_runs[col];const auto& after=render_.display.graph.ref_runs[col];
                if(!full)neptun_a05::dirty_runs(dirty,before,after);before=after;
            }
            if(dirty.lo>=unsigned(h))continue;
            if(dirty.hi>=unsigned(h))dirty.hi=uint8_t(h-1);
            neptun_a05::paint_column_compact(render_.column_buf,ink,dirty,render_.display.graph.next_runs[col],ref_trace_?&render_.display.graph.ref_runs[col]:nullptr,
                unsigned(h),flags|(neptun_a05::vertical_grid(col)?4u:0u)|((col&1u)<<3)|((col&4u)?16u:0u));
            const unsigned count=unsigned(dirty.hi)-dirty.lo+1u;
            for(unsigned px=neptun_a05::screen_begin(col);px<neptun_a05::screen_begin(col+1);++px){
                write_pixels(x+int(px),top+int(dirty.lo),1,count,render_.column_buf+dirty.lo);
            }
            render_.display.graph.old_runs[col]=render_.display.graph.next_runs[col];
        }
        last_ap_=ap;last_horizontal2_=horizontal2;last_m1_=m1;last_m2_=m2;last_peak_col_=peak_col;last_peak_top_=peak_top;last_horizontal_=horizontal;
#endif
        reference_dirty_=false;
        }
        last_top_=top;last_x_=x;last_h_=h;render_valid_=true;
    }
    uint32_t take_paint_ticks(){const auto v=paint_ticks_;paint_ticks_=0;return v;}
    void paint(Painter& p) override {const auto start=chTimeNow();paint_live(p,screen_rect());paint_ticks_+=chTimeNow()-start;}
private:
    int32_t keypad_value_{-1};unsigned keypad_action_{0};
    unsigned quick_index_{0},quick_touch_{12};
    int quick_delta_{0};bool keypad_{false},quick_edit_{false},quick_armed_{false};
    uint32_t view_rate_{0};unsigned display_depth_{80};
    unsigned quick_column_{255};
    const neptun_a05::SavedTrace* ref_trace_{nullptr};
    unsigned ref_number_{0};
    neptun_khz::Peak cached_peak_{};
    uint8_t peak_state_{0};bool spectrum_dirty_{true},reference_dirty_{false};
    uint8_t quick_selected_{255},text_ink_[5]{};
    unsigned last_ap_{255},last_horizontal2_{255},last_m1_{255},last_m2_{255},last_peak_col_{255},last_peak_top_{255},last_horizontal_{255};
    int last_top_{0},last_x_{0},last_h_{0};bool render_valid_{false},waiting_{false};
    uint32_t paint_ticks_{0};
    uint8_t write_y_{255},archive_flags_{0},time_count_{0};
    bool history_active_{false};
    uint32_t time_step_{0},time_origin_{0};
    neptun_config::Channel channel_{};
    neptun_khz::Trace trace_{};
    neptun_a05::Markers markers_{};
    // One aggregate owner. Old reference runs are display-only (410 B).
    struct GraphRuns {
        neptun_a05::ColumnRun old_runs[live_width],next_runs[live_width];
        neptun_a05::ColumnRun ref_runs[live_width],old_ref_runs[live_width];
    };
    struct HistoryRows {uint32_t ticks[92],pending_ticks[neptun_a05::WaterfallHistory::rows];uint8_t rows[marker_rows][neptun_a05::WaterfallHistory::stride];};
    static_assert(sizeof(HistoryRows)<=sizeof(GraphRuns),"Sparse history must fit baseline graph RAM");
    static_assert(std::is_trivially_destructible<GraphRuns>::value&&std::is_trivially_destructible<HistoryRows>::value);
    union DisplayRows {GraphRuns graph;HistoryRows history;DisplayRows():graph{}{}};
    struct RenderBuffers {
        int32_t quick_cache[12];
        char messages[3][30],text_cache[5][46];
        Color column_buf[neptun_a05::screen_width];
        neptun_khz::Column columns[live_width];
        DisplayRows display;
    } render_{};
    neptun_a05::WaterfallHistory waterfall_{};
};
// Single button implementation; only CSV handles encoder events.
class CompactButton final:public Button {
public:
    __attribute__((noipa)) CompactButton(Rect r,const char* title,int* direction=nullptr):Button{r,title,false},direction_{direction},label_{title}{}
    __attribute__((noipa)) ~CompactButton() override {}
    void set_text(const char* value){label_=value;Button::set_text(value);}
    void direction(int* d){direction_=d;}
    __attribute__((noipa)) void paint(Painter& p) override {
        const auto r=screen_rect();
        const Style& paint_style=has_focus()||highlighted()?pal::quick_style[3]:pal::button_style;
        p.fill_rectangle(r,paint_style.background);
        if(r.width()==50)fill_rect(p,r.left()+50,r.top(),2,r.height(),pal::bg);
        const auto text=local_view(label_);
        p.draw_string(Point{r.left()+(r.width()-int(text.size())*5)/2,r.top()+(r.height()-8)/2},paint_style,text);
    }
    bool on_encoder(const EncoderEvent e) override {
        if(!direction_)return false;
        if(e)accumulate_delta(*direction_,e);
        return true;
    }
private:
    int* direction_;
    const char* label_;
};
class M4LabView;
class SetupGrid final:public Widget {
public:
    __attribute__((noipa)) explicit SetupGrid(M4LabView& owner):Widget{Rect{4,0,232,244}},owner_{owner}{set_focusable(true);}
    void reset();
    void paint(Painter& p) override;
    bool on_key(const KeyEvent e) override;
    bool on_encoder(const EncoderEvent e) override;
    bool on_touch(const TouchEvent e) override;
private:
    M4LabView& owner_;
    unsigned pressed_{neptun_a05::SetupCursor::count};
    bool armed_{false};
    void choose(unsigned index);
};
class M4LabView final : public View {
public:
    explicit M4LabView(NavigationView& nav);
    M4LabView(const M4LabView&)=delete;
    M4LabView& operator=(const M4LabView&)=delete;
    ~M4LabView() override {plot.release_band();shutdown_owned();if(settings_pending_)save_settings();}
    std::string title() const override {return "n-SPECTR";}
    void focus() override {if(setup_)setup_grid.focus();else if(archive_menu_)setup_save.focus();else start_button.focus();}
private:
    friend class SetupGrid;
    enum class StorageJob:uint8_t { Idle, Wide, Narrow, ReadCompare, ProjectHold, ProjectRef };
    // Dense scalar state first, then aggregate state, before large widgets.
    uint32_t seq_{0},gaps_{0};
    uint32_t live_request_{0},csv_request_{0};
    uint32_t saved_rate_{0},saved_bandwidth_{0};
    neptun_a05::CsvDeferred csv_pending_{};uint8_t csv_auto_{0};bool archive_menu_{false};
    int csv_direction_{0};
    neptun_a05::SetupCursor setup_cursor_{};
    int setup_delta_{0};bool setup_select_{false};
    unsigned run_label_{0};
    uint32_t settings_changed_{0};
    NavigationView& nav_;
    uint32_t tile_index_{0};
    unsigned export_index_{0};
    unsigned settings_slot_{1};
    uint32_t applied_rate_{0};
    unsigned file_no_{0},csv_file_no_{0};
    unsigned hold_raw_no_{neptun_a05::csv_none},project_end_{0};
    uint32_t project_seq_{0};
    unsigned archive_no_{neptun_a05::csv_none},archive_candidate_{neptun_a05::csv_none},archive_rows_{0},committed_rows_{0},archive_pos_{0},archive_end_{0};
    LabState state_{LabState::Cold};
    bool owned_{false};
    bool live_running_{false},live_quiet_{false},rx_enabled_{false};
    uint8_t saved_lna_{0},saved_vga_{0};
    bool saved_amp_{false};
    bool setup_{false};
    bool settings_pending_{false},resume_quick_{false};
    bool pretuned_{false};uint32_t pretuned_at_{0};
    bool pending_{false};uint32_t requested_at_{0};
    bool tile_ready_{false},settling_{false};
    StorageJob storage_job_{StorageJob::Idle};
    bool record_open_{false};
    bool captured_valid_{false};
    uint16_t csv_open_no_{0},csv_loaded_no_{0};
    bool hold_{false},hold_capture_{false},resume_after_storage_{false};
    bool archive_write_{false},archive_read_{false},archive_ready_{false},archive_parser_ready_{false};
    rf::Frequency saved_center_{0};
    ReceiverModel::Mode saved_mode_{ReceiverModel::Mode::SpectrumAnalysis};
    neptun_a05::Markers markers_{};
    neptun_config::SweepStats speed_{};
    neptun_config_wire::Profile profile_{};uint32_t tune_ticks_{};
    neptun_config::Channel channel_{},captured_config_{};
    neptun_spectrum::Frame captured_{};
    neptun_khz::Grid grid_{};
    neptun_khz::CsvWriter recording_{};
    neptun_cal::Reference reference_{};
    neptun_cal::Diagnostic captured_diag_{};
    neptun_config::Channel target_view_{};
    neptun_a05::Markers target_markers_{};
    void capture_live();
    void finish_live();
    void continue_capture();
    void captured_early();
    bool retire_capture(bool wait);
    void show_speed();
    void disable_live_radio();
    void live_fault(const char* hint="NEPTUN RX OWNERSHIP");
    void ensure_image();
    neptun_rx_result::Status read_live_result() const;
    bool valid_live_request() const;
    void clear_live_grant();
    uint32_t live_fs()const{return neptun_config::sample_rate(channel_);}
    SetupGrid setup_grid{*this};
    Text setup_result{{4,260,232,16}};
    CompactButton setup_save{{95,278,36,26},"CSV",&csv_direction_};
    CompactButton setup_button{{57,278,36,26},"SET"};
    CompactButton start_button{{4,278,51,26},"START"};
    CompactButton exit_button{{133,278,50,26},"FULL"};
    CompactButton view_button{{185,278,51,26},"VIEW"};
    // One value-initialized owner for all storage and capture work buffers.
    // No buffer sharing between simultaneous operations, same extents.
    struct StorageBuffers {
        FIL record_file,cache_input;
        neptun_export::CacheTile export_tile;
        neptun_a05::ArchiveBlock archive_block;
        uint8_t captured_bins[2048];
        union Scratch {
            char output[1024];
            neptun_a05::SavedTrace incoming;
            Scratch():output{}{}
        } scratch;
        static_assert(sizeof(Scratch)==sizeof(neptun_a05::SavedTrace),"No additional CSV scratch RAM");
        static_assert(std::is_trivially_destructible<neptun_a05::SavedTrace>::value,"CSV scratch lifetime");
    } buffers_{};
    bool open_hold_raw();
    bool read_hold_tile(unsigned n);
    void hold_error(const char* note);
    bool export_cache();
    void storage_step();
    void storage_progress(const char* label,unsigned pct);
    void finish_storage(bool ok,const char* reason=nullptr);
    bool close_record();
    bool prepare_grid(bool retain=false);
    bool prepare_tile();
    void sync_run_button();
    bool tune_checked(int64_t center);
    void archive_open_error(const char* why,bool opened);
    bool retire_for_archive(bool resume);
    bool begin_archive_job(StorageJob job,const neptun_config::Channel& c,neptun_csv_wire::Packet& packet);
    bool make_archive(unsigned n);
    void discard_archive();
    void remove_archive(unsigned& number);
    void discard_candidate();
    bool project_cached(const neptun_config::Channel& c);
    bool cache_rows(const uint8_t* data,unsigned n,bool last=false);
    void project_reference(const neptun_config::Channel& c,const neptun_a05::Markers& m,bool resume);
    void project_hold(const neptun_config::Channel& c,const neptun_a05::Markers& m);
    bool publish_hold();
    void stage_view(const neptun_config::Channel& c,const neptun_a05::Markers& m);
    void adopt_target_view();
    void attach_saved_reference();
    void mark_settings_dirty();
    void refresh_reference();
    bool open_csv(unsigned n);
    void browse_csv(int direction);
    void csv_file_note();
    bool csv_rpc(neptun_csv_wire::Packet& packet,unsigned op,const uint8_t* data=nullptr,unsigned length=0);
    void setup_open();
    void setup_refresh();
    void invalidate_measurement(const neptun_config::Channel& c);
    void start_storage(const char* status);
    void setup_close();
    void archive_menu(bool open);
    void archive_command();
    void accept_csv();
    void cancel_csv();
    void edit_setup(int d,bool select,int32_t number=-1);
    void save_measurement();
    F10E_UI_ATTR void csv_status(const char* s){if(setup_)text_literal(setup_result,s);else set_note(s);}
    const char* live_block_reason() const;
    void measure_live(bool focus_run=true,bool retain=false);
    void stop_live(bool focus_run=true);
    SpectrumPlot plot{};
    neptun_a05::SavedTrace saved_trace_{},staged_ref_{};
    void visibility();
    F10E_UI_ATTR void message(bool note,const char* v){plot.message(note,local_view(v));}
    __attribute__((noipa)) void set_status(const char* v){message(false,v);}
    __attribute__((noipa)) void set_note(const char* v){message(true,v);}
    F10E_UI_ATTR void set_messages(const char* status,const char* note){set_status(status);set_note(note);}
    __attribute__((noipa)) void stop_error(const char* status){disable_live_radio();state_=LabState::Stopped;plot.fail_wait();set_status(status);}
    bool channel_empty() const;
    void show_frame(uint32_t fft_ticks);
    void start();
    void stop();
    void full_snapshot();
    void sample();
    void shutdown_owned();
    MessageHandlerRegistration frame_handler{Message::ID::DisplayFrameSync,[this](const Message* const){sample();}};
    MessageHandlerRegistration capture_handler{Message::ID::SpecAnCaptured,[this](const Message* const p){
        const auto& v=*static_cast<const SpecAnCapturedMessage*>(p);
        if(!pending_||v.seq!=live_request_)return;
        if(v.gen==neptun_config_wire::captured_generation)captured_early();
        else if(v.gen==neptun_config_wire::bulk_generation)finish_live();
    }};
    void open_keypad(int32_t value);
    const neptun_config::Channel* view_bounds()const;
    void quick_apply(const neptun_config::Channel& c,const neptun_a05::Markers& m,bool resume);
    bool quick_edit(unsigned id,int d,unsigned col,bool numeric,bool resume);
    void flush_settings();
    void flush_due();
    void bind_button(Button& b,unsigned id);
    void button_selected(Button& b);
    neptun_a05::SettingsRecord saved_settings_{};
    bool storage_idle()const;
    void load_settings();
    bool save_settings();
};
M4LabView::M4LabView(NavigationView& nav):nav_{nav}{
    add_children({&plot,&start_button,&exit_button,
                  &setup_result,&setup_save,&setup_button,&setup_grid,&view_button});
    unsigned id=0;for(auto* button:{&start_button,&setup_button,&setup_save,&exit_button,&view_button})bind_button(*button,id++);
    load_settings();plot.set_depth(channel_.depth);
    neptun_a05::keep_markers_visible(channel_,markers_);
    plot.set_channel(channel_);plot.set_markers(markers_);
    if(const auto* why=live_block_reason())set_status(why);
    visibility();
}
__attribute__((noipa)) void M4LabView::bind_button(Button& b,unsigned id){
    b.id=id;
    b.on_select=[this](Button& button){button_selected(button);};
}
__attribute__((noipa)) void M4LabView::cancel_csv(){
    csv_pending_.cancel();csv_auto_=0;csv_direction_=0;
}
__attribute__((noipa)) void M4LabView::accept_csv(){
    csv_auto_=0;
    if(!csv_pending_.active()){csv_status("CHOOSE CSV");return;}
    if(open_csv(csv_pending_.number))cancel_csv();
}
// One visible control layer: SAVE / OPEN (REF) / NEXT / BACK.
// The file selector is the same CSV control, encoder can go both ways.
// No implicit OPEN when the operator pauses while browsing.
__attribute__((noipa)) void M4LabView::archive_menu(bool open){
    archive_menu_=open;view_button.hidden(open);plot.clear_quick();setup_delta_=0;
    if(open){
        cancel_csv();csv_direction_=-1;start_button.set_text("SAVE");
    }else{
        run_label_=UINT32_MAX;sync_run_button();
    }
    exit_button.set_parent_rect(Rect{133,278,open?103:50,26});
    setup_button.set_text(open?(live_running_?"REF":"OPEN"):"SET");
    setup_save.set_text(open?"NEXT":"CSV");exit_button.set_text(open?"BACK":"FULL");
    if(!open)view_button.set_text("VIEW");
    (open?setup_save:start_button).focus();
}
__attribute__((noipa)) void M4LabView::archive_command(){
    if(!csv_pending_.active()||csv_direction_){csv_status("CHOOSE CSV");return;}
    archive_menu(false);csv_auto_=2;
}
__attribute__((noipa)) void M4LabView::button_selected(Button& b){
    if(b.id==4){plot.next_view();return;}
    if(storage_job_!=StorageJob::Idle){
        if(b.id==0){resume_after_storage_=false;finish_storage(false,"CANCELLED");}
        else set_note("BUSY / CANCEL");
        cancel_csv();plot.clear_quick();setup_delta_=0;setup_select_=false;
        return;
    }
    if(archive_menu_){
        if(b.id==3){cancel_csv();archive_menu(false);}
        else if(b.id==1)archive_command();
        else if(b.id==2)accumulate_delta(csv_direction_,1);
        else if(b.id==0){
            cancel_csv();archive_menu(false);
            resume_after_storage_=live_running_;
            if(live_running_)stop_live();
            save_measurement();
            if(!live_running_&&storage_job_==StorageJob::Idle)resume_after_storage_=false;
        }
        return;
    }
    if(b.id==2&&!setup_){
        if(record_open_){set_note("CSV BUSY");return;}
        archive_menu(true);return;
    }
    cancel_csv();
    if(b.id==1){if(!setup_&&!archive_menu_)setup_open();}
    else if(b.id==3){
        if(setup_)setup_close();else full_snapshot();
    }else if(b.id==0&&!setup_){
        if(live_running_)stop();else start();
    }
}
void M4LabView::visibility(){
    const bool keypad=plot.keypad_active();
    plot.invalidate();
    const bool show_setup=setup_&&!keypad,hide=setup_||keypad;
    if(hide)plot.release_band();
    plot.hidden(hide);
    sync_run_button();start_button.hidden(hide);
    exit_button.set_parent_rect(show_setup?Rect{4,280,232,24}:Rect{133,278,50,26});
    exit_button.set_text(show_setup?"BACK":"FULL");
    exit_button.hidden(keypad);
    setup_button.hidden(hide);
    setup_save.hidden(hide);
    view_button.hidden(hide||archive_menu_);
    setup_result.hidden(!show_setup);
    setup_grid.hidden(!show_setup);
    set_dirty();
}
// Shared checked FatFs operations. Always close, even after a failed IO.
static F10E_STORAGE_ATTR bool read_exact(FIL& file,void* data,UINT length){
    UINT count=0;
    return f_read(&file,data,length,&count)==FR_OK&&count==length;
}
static F10E_STORAGE_ATTR bool sync_close(FIL& file){
    const auto synced=f_sync(&file),closed=f_close(&file);
    return synced==FR_OK&&closed==FR_OK;
}
static bool read_exact_close(FIL& file,void* data,UINT length){
    const bool ok=read_exact(file,data,length);
    const auto closed=f_close(&file);
    return ok&&closed==FR_OK;
}
static F10E_STORAGE_ATTR unsigned read_record(FIL& file,const char16_t* path,neptun_a05::SettingsRecord& r){
    constexpr auto size=neptun_a05::SettingsRecord::size;void* data=r.bytes;
    const auto opened=f_open(&file,reinterpret_cast<const TCHAR*>(path),FA_READ);
    if(opened!=FR_OK)return opened==FR_NO_FILE||opened==FR_NO_PATH?0:2;
    if(f_size(&file)!=size){f_close(&file);return 2;}
    return read_exact_close(file,data,size)?1:2;
}
static unsigned read_slot(FIL& file,unsigned slot,neptun_a05::SettingsRecord& r){
    char16_t path[21];neptun_a05::make_record_path<false>(path,slot,0);
    return read_record(file,path,r);
}
static __attribute__((noipa)) bool ensure_dir(const char16_t* path){
    const auto rc=f_mkdir(reinterpret_cast<const TCHAR*>(path));
    return rc==FR_OK||rc==FR_EXIST;
}
static bool write_record(unsigned slot,const neptun_a05::SettingsRecord& next,neptun_a05::SettingsRecord& check){
    constexpr auto size=neptun_a05::SettingsRecord::size;const void* data=next.bytes;
    char16_t path[21];neptun_a05::make_record_path<false>(path,slot,0);
    if(!ensure_dir(u"/NEPTUN"))return false;
    FIL file{};if(f_open(&file,reinterpret_cast<const TCHAR*>(path),FA_WRITE|FA_CREATE_ALWAYS)!=FR_OK)return false;
    const bool complete=write_exact(&file,data,size);
    const bool closed=sync_close(file);
    return complete&&closed&&read_record(file,path,check)==1&&std::memcmp(data,check.bytes,size)==0;
}
F10E_STORAGE_ATTR bool M4LabView::storage_idle()const{
    return storage_job_==StorageJob::Idle&&state_!=LabState::Error&&!live_running_&&!rx_enabled_&&!record_open_&&(!owned_||live_quiet_);
}
F10E_STORAGE_ATTR void M4LabView::load_settings(){
    neptun_a05::encode_settings(saved_settings_,0,channel_,reference_,markers_);
    bool found=false,bad=false;
    neptun_a05::SettingsRecord candidate;
    FIL file{};
    for(unsigned slot=0;slot<2;++slot){
        unsigned r=read_slot(file,slot,candidate);
        if(!r)continue;
        if(r!=1){bad=true;continue;}
        neptun_config::Channel c;neptun_cal::Reference ref;neptun_a05::Markers m;
        if(!neptun_a05::decode_settings(candidate,c,ref,m)){bad=true;continue;}
        if(!found||neptun_a05::newer_generation(neptun_a05::get32(candidate.bytes+4),neptun_a05::get32(saved_settings_.bytes+4))){
            found=true;settings_slot_=slot;saved_settings_=candidate;channel_=c;reference_=ref;reference_.enabled=false;markers_=m;neptun_a05::keep_markers_visible(c,markers_);
        }
    }
    if(!found&&bad)set_status("SETTINGS DEFAULT / RF OFF");
}
F10E_STORAGE_ATTR bool M4LabView::save_settings(){
    if(!storage_idle())return false;
    auto settings=hold_?captured_config_:channel_;
    settings.step_khz=channel_.step_khz;settings.depth=channel_.depth;
    neptun_a05::SettingsRecord next;
    if(!neptun_a05::encode_settings(next,neptun_a05::get32(saved_settings_.bytes+4)+1u,settings,reference_,markers_))return false;
    if(neptun_a05::same_payload(next,saved_settings_))return true;
    const unsigned slot=settings_slot_^1u;neptun_a05::SettingsRecord check;
    if(!write_record(slot,next,check))return false;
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
    if(archive_menu_)return;
    const unsigned mode=storage_job_!=StorageJob::Idle?2u:unsigned(live_running_);
    if(run_label_!=mode){
        run_label_=mode;
        start_button.set_text(mode==2?"CANCEL":mode?"STOP":"START");
    }
}
bool M4LabView::close_record(){
    if(!record_open_)return true;
    record_open_=false;
    return sync_close(buffers_.record_file);
}
bool M4LabView::prepare_grid(bool retain){
    if(!grid_.configure(channel_.start_khz,channel_.stop_khz,
        live_fs(),neptun_config::fft_size(channel_),neptun_config::sweep_width(channel_,record_open_)))return false;
    tile_index_=0;tile_ready_=false;settling_=false;
    profile_.reset();tune_ticks_=0;plot.take_paint_ticks();
    if(retain){const auto& old=plot.trace().geometry();
        retain=old.lo==grid_.lo&&old.hi==grid_.hi&&old.width==grid_.width&&old.fft==grid_.fft&&old.step==grid_.step&&old.count==grid_.count;}
    return retain?plot.trace().begin_pass():plot.configure_trace(grid_);
}
bool M4LabView::prepare_tile(){
    const auto started=chTimeNow();
    if(!plot.trace().collecting()){
        if(!plot.trace().complete()||!plot.trace().begin_pass())return false;
        tile_index_=0;
    }
    neptun_khz::Tile tile{};
    if(!grid_.tile(tile_index_,tile))return false;
    auto& rx=portapack::receiver_model;
    const bool change=rx.target_frequency()!=sdk_hz(tile);
    settling_=change||(pretuned_&&!neptun_config_wire::pretune_settled(chTimeNow(),pretuned_at_));
    pretuned_=false;
    if(change){
        // Pinned PRALINE stock spectrum uses this same fast-retune switch.
        // Scope it to a single owned tune; CSV acquisition keeps its old timing.
        const bool fast=neptun_config::fast_wide(channel_,record_open_);
        if(fast)radio::set_fast_retune(true);
        rx.set_target_frequency(sdk_hz(tile));
        if(fast)radio::set_fast_retune(false);
    }
    if(!tune_checked(sdk_hz(tile)))return false;
    tile_ready_=true;tune_ticks_=chTimeNow()-started;
    return true;
}
bool M4LabView::tune_checked(int64_t center){
    // ReceiverModel is the sole RF tuning owner. This is model readback only.
    auto& rx=portapack::receiver_model;
    if(rx.target_frequency()!=center||rx.sampling_rate()!=live_fs())return false;
    applied_rate_=rx.sampling_rate();
    return true;
}
void M4LabView::measure_live(bool focus_run,bool retain){
    if(storage_job_!=StorageJob::Idle||live_running_||setup_||state_==LabState::Error)return;
    if(!valid_live_request()){plot.fail_wait();set_note("MIN SPAN 10 kHz");return;}
    if(const auto* why=live_block_reason()){
        plot.fail_wait();set_messages(why,"");return;
    }
    if(hold_){retain=false;hold_=false;hold_raw_no_=neptun_a05::csv_none;plot.set_channel(channel_);}
    captured_valid_=false;if(!retain)plot.clear();
    neptun_khz::Tile first_tile{};
    if(!prepare_grid(retain)||!grid_.tile(0,first_tile)){
        plot.fail_wait();set_messages("RANGE SETUP ERROR","RETRY");return;
    }
    if(record_open_){
        neptun_export::CacheHeader header;header.set(channel_,unsigned(grid_.count));
        if(!write_exact(&buffers_.record_file,&header,sizeof(header))){close_record();plot.fail_wait();set_status("CACHE HEADER ERROR");return;}
    }
    auto& rx=portapack::receiver_model;
    saved_rate_=rx.sampling_rate();
    saved_bandwidth_=rx.baseband_bandwidth();
    saved_mode_=rx.modulation();
    saved_lna_=rx.lna();saved_vga_=rx.vga();
    saved_amp_=rx.rf_amp();saved_center_=rx.target_frequency();
    const auto center=sdk_hz(first_tile);
    rx.set_target_frequency(center);
    if(rx.target_frequency()!=center){
        rx.set_target_frequency(saved_center_);
        plot.fail_wait();set_messages("RX TUNE SET ERROR","");return;
    }
    ensure_image();
    rx.set_modulation(ReceiverModel::Mode::SpectrumAnalysis);
    rx.set_sampling_rate(live_fs());rx.set_baseband_bandwidth(neptun_config::fast_wide(channel_,record_open_)?15000000u:12000000u);
    rx.set_rf_amp(channel_.amp!=0);rx.set_lna(channel_.lna);rx.set_vga(channel_.vga);rx.set_hidden_offset(0);
    rx.enable();rx_enabled_=true;
    if(!tune_checked(center)){
        disable_live_radio();plot.fail_wait();set_messages("RX MODEL ERROR","");return;
    }
    live_running_=true;state_=LabState::Live;tile_ready_=true;settling_=true;
    if(!record_open_){speed_.reset();plot.message(2,{});}
    set_messages(record_open_?(hold_capture_?"HOLD CAPTURE / WAIT":"CSV CAPTURE / RX"):"LIVE / WAIT","");
    if(!retain)plot.wait_for_data();
    sync_run_button();if(focus_run)start_button.focus();capture_live();
}
void M4LabView::disable_live_radio(){
    live_running_=false;
    if(pending_&&!retire_capture(true)){live_fault();return;}
    // F9 finite-only: every terminal result proves physical retirement.
    if(owned_&&!live_quiet_){live_fault();return;}
    tile_ready_=false;settling_=false;pretuned_=false;
    if(owned_)clear_live_grant();
    plot.trace().freeze();sync_run_button();
    if(!rx_enabled_){close_record();return;}
    auto& rx=portapack::receiver_model;
    rx.disable();rx_enabled_=false;
    rx.set_target_frequency(saved_center_);
    rx.set_modulation(saved_mode_);rx.set_sampling_rate(saved_rate_);
    rx.set_baseband_bandwidth(saved_bandwidth_);rx.set_rf_amp(saved_amp_);
    rx.set_lna(saved_lna_);rx.set_vga(saved_vga_);
    close_record();
}
__attribute__((noipa)) void M4LabView::ensure_image(){
    if(owned_)return;
    baseband::run_image(portapack::spi_flash::image_tag_t{'N','M','E','2'});
    owned_=true;live_quiet_=true;csv_request_=0;
}
__attribute__((noipa)) neptun_rx_result::Status M4LabView::read_live_result() const{
    return neptun_rx_result::read(shared_memory.bb_data.data,live_request_);
}
__attribute__((noipa)) bool M4LabView::valid_live_request() const{
    return neptun_config::valid_live_request(channel_);
}
__attribute__((noipa)) void M4LabView::clear_live_grant(){
    neptun_config_wire::clear_grant(shared_memory.bb_data.data);
}
__attribute__((noipa)) void M4LabView::live_fault(const char* hint){
    // Never retune, release, or exit while M4 ownership is uncertain.
    live_running_=false;state_=LabState::Error;
    set_messages("RX OWNERSHIP FAULT","POWER OFF");
    chDbgPanic(hint);
}
void M4LabView::capture_live(){
    if(!live_running_||pending_)return;
    neptun_khz::Tile tile{};
    if(!owned_||!live_quiet_||live_request_==UINT32_MAX||live_block_reason()){live_fault();return;}
    if(!tile_ready_||!grid_.tile(tile_index_,tile)||!tune_checked(sdk_hz(tile))){
        stop_error("RX PLAN / MODEL ERROR");return;
    }
    const uint8_t settle=settling_?(neptun_config::fast_wide(channel_,record_open_)?1:2):0;
    neptun_config_wire::Request r{channel_.hann,channel_.fft_shift,channel_.average,0,settle,true}; // Recovery: finite RX for every span
    r.early=neptun_config::fast_wide(channel_,record_open_);
    clear_live_grant();
    ++live_request_;
    if(!neptun_config_wire::publish(shared_memory.bb_data.data,live_request_,r)){live_fault();return;}
    requested_at_=chTimeNow();pending_=true;live_quiet_=false;
    baseband::spectrum_streaming_start();
}
bool M4LabView::retire_capture(bool wait){
    if(!pending_)return live_quiet_;
    do{
        const auto result=read_live_result();
        if(result!=neptun_rx_result::Status::Invalid){
            if(result==neptun_rx_result::Status::Fault||!shared_memory.baseband_ready||shared_memory.m4_panic_msg[0]){
                const auto why=neptun_config_wire::ring_diag_read(shared_memory.bb_data.data,live_request_);
                const char* hint=why==1?"NEPTUN RX ARM":why==2?"NEPTUN RX GATE":
                    why==3?"NEPTUN RX QUIET":why==4?"NEPTUN RX SESSION":
                    why==5?"NEPTUN RX DSP":why==6?"NEPTUN RX DMA ACTIVE":why==8?"NEPTUN RX SGPIO":"NEPTUN RX OWNERSHIP";
                live_fault(hint);return false;
            }
            // A valid result alone is not ownership. Wait for the command
            // pointer to retire, retaining pending_ and the original timeout.
            if(!shared_memory.baseband_message){
                live_quiet_=true;pending_=false;return true;
            }
        }
        if(shared_memory.m4_panic_msg[0]||chTimeNow()-requested_at_>=MS2ST(3000)){live_fault();return false;}
        if(wait)chThdSleep(1);
    }while(wait);
    return false;
}
void M4LabView::captured_early(){
    if(!live_running_||!pending_||pretuned_||!neptun_config::fast_wide(channel_,record_open_))return;
    // Only a matching finite quiet proof permits early RETUNE. No grant
    // or next capture is issued until the normal result is consumed.
    if(neptun_config_wire::session_read(shared_memory.bb_data.data,
        neptun_config_wire::early_release_offset,live_request_)!=neptun_rx_result::Status::Complete)return;
    neptun_khz::Tile current{},next{};
    if(!grid_.tile(tile_index_,current)||!tune_checked(sdk_hz(current)))return;
    const auto index=tile_index_+1<grid_.count?tile_index_+1:0;
    if(!grid_.tile(index,next))return;
    auto& rx=portapack::receiver_model;
    if(rx.target_frequency()==sdk_hz(next))return;
    radio::set_fast_retune(true);
    rx.set_target_frequency(sdk_hz(next));
    radio::set_fast_retune(false);
    if(!tune_checked(sdk_hz(next)))return;
    pretuned_at_=chTimeNow();pretuned_=true;
    // Do not write the grant/profile overlay during the active request.
}
void M4LabView::finish_live(){
    if(!live_running_||!pending_)return;
    const auto received=chTimeNow();
    if(!retire_capture(false)){if(!pending_)live_fault();return;}
    const auto result=read_live_result();
    const unsigned n=neptun_config::fft_size(channel_);
    const bool wide=neptun_config::wide(channel_);
    neptun_khz::Tile tile{};
    if(!tile_ready_||!grid_.tile(tile_index_,tile)){stop_error("RX PLAN / MODEL ERROR");return;}
    tile_ready_=false;captured_valid_=false;
    neptun_config_wire::Bulk v{};
    bool complete=result==neptun_rx_result::Status::Complete&&
        neptun_config_wire::read_bulk(shared_memory.bb_data.data,live_request_,n,v)&&v.flags==0&&
        neptun_config_wire::copy_bulk(shared_memory.bb_data.data,v,reinterpret_cast<const volatile uint8_t*>(uintptr_t(v.address)),buffers_.captured_bins);
    if(complete){captured_.seq=v.seq;captured_.tick=v.tick;captured_.fft_ticks=v.fft_ticks;}
    if(complete&&!pretuned_&&!tune_checked(sdk_hz(tile)))complete=false;
    if(complete&&!plot.trace().accept(tile_index_,buffers_.captured_bins,n))complete=false;
    if(!complete){
        if(gaps_!=UINT32_MAX)++gaps_;
        disable_live_radio();plot.clear();
        state_=LabState::Stopped;set_note("");
        set_status(result==neptun_rx_result::Status::NoData?"RX NO DATA":
            result==neptun_rx_result::Status::DmaError?"RX DMA ERROR":"RX FRAME INVALID");
        return;
    }
    if(wide&&!record_open_){
        neptun_config_wire::Timing t{};
        const bool ok=neptun_config_wire::timing_read(shared_memory.bb_data.data,live_request_,t);
        profile_.add(tune_ticks_,received-requested_at_,chTimeNow()-received,t,ok);
    }
    plot.data_ready();
    if(!record_open_)set_status("");
    if(record_open_){
        neptun_export::CacheTile tile{unsigned(tile_index_),live_request_,captured_.tick,0};
        tile.digest=neptun_export::CacheTile::hash(tile.index,tile.seq,tile.tick,buffers_.captured_bins,n);
        if(!write_exact(&buffers_.record_file,&tile,sizeof(tile))||!write_exact(&buffers_.record_file,buffers_.captured_bins,n)){
            stop_error("CSV WRITE ERROR");set_note("INCOMPLETE / RF OFF");return;
        }
        if(plot.trace().complete()){
            const bool closed=close_record();
            disable_live_radio();state_=LabState::Stopped;
            captured_config_=channel_;captured_valid_=closed;hold_=closed;
            hold_raw_no_=closed?csv_file_no_:neptun_a05::csv_none;
            const bool only=hold_capture_;hold_capture_=false;
            show_frame(captured_.fft_ticks);
            if(!closed){resume_after_storage_=false;set_messages("CSV INCOMPLETE","");}
            else if(only)set_messages("HOLD / RF OFF","");
            else if(!export_cache()){resume_after_storage_=false;set_messages("CSV INCOMPLETE","");}
            start_button.focus();return;
        }
    }
    ++tile_index_;
    if(!wide||plot.trace().complete()){
        captured_config_=channel_;captured_valid_=true;
        if(!wide){
            neptun_khz::Peak peak{};
            const uint8_t level=plot.spectrum_peak(peak)?peak.sample.level:0;
            captured_diag_.ref=reference_;captured_diag_.seq=captured_.seq;
            captured_diag_.rate=applied_rate_;captured_diag_.model_ok=true;
            captured_diag_.peak_key=level?peak.sample.key:0;
            captured_diag_.dbfs=int16_t(int(level)-80);captured_diag_.peak_valid=level!=0;
        }
        show_frame(captured_.fft_ticks);
        if(wide){
            if(!record_open_){profile_.finish(plot.take_paint_ticks());show_speed();}
        }else{
            set_status("");
            if(!csv_pending_.active())set_note("");
            show_speed();
        }
    }
    continue_capture();
}
__attribute__((noipa)) void M4LabView::continue_capture(){
    // Filename-only SD operations at the existing finite retirement boundary.
    if(csv_direction_&&!record_open_&&!pending_&&live_quiet_){const int d=csv_direction_;csv_direction_=0;browse_csv(d);}
    if(!prepare_tile()){stop_error("RX PLAN / TUNE ERROR");return;}
    capture_live();
}
void M4LabView::stop_live(bool focus_run){
    if(state_==LabState::Error)return;
    const bool recording=record_open_;
    disable_live_radio();state_=LabState::Stopped;plot.fail_wait();
    if(recording){hold_capture_=resume_after_storage_=false;captured_valid_=hold_=false;}
    set_messages("",recording?"CSV INCOMPLETE":"");
    if(focus_run)start_button.focus();
}

// Same stock FrequencyKeypadView and push_view ownership as G11.
// Frequency fields use the native GHz/MHz/kHz keypad. Convert the displayed
// Hz back to the existing exact half-kHz domain without changing validation.
// Shared stock ownership transfer avoids duplicate template destructors.
static __attribute__((noipa)) void show_owned(NavigationView& nav,View* v){
    nav.push_view(std::unique_ptr<View>(v));
}
__attribute__((noipa)) void M4LabView::open_keypad(int32_t value){
    plot.keypad_begin();
    auto* keypad=new FrequencyKeypadView(nav_,rf::Frequency(uint64_t(uint32_t(value)*125u)<<2u));
    // The pinned constructor creates an empty callback. Construct the owned
    // closure directly to avoid an unrelated std::_Any_data swap COMDAT.
    using Callback=decltype(keypad->on_changed);
    keypad->on_changed.~Callback();
    new(static_cast<void*>(&keypad->on_changed)) Callback([this](rf::Frequency hz){
        int32_t result=-1;
        if(hz>=0&&hz<=10000000000LL){
            unsigned high=0;
            while(hz>=4000000000LL){hz-=4000000000LL;high+=8000000u;}
            const unsigned v=unsigned(hz),q=v/500u;
            if(q*500u==v)result=int32_t(high+q);
        }
        plot.keypad_result(1,result);
    });
    show_owned(nav_,keypad);
    if(!nav_.set_on_pop([this](){if(!plot.keypad_action())plot.keypad_result(2,-1);})){
        resume_quick_=false;
        nav_.pop();plot.keypad_end();visibility();set_note("EDITOR NAV ERROR");
    }
}
// One lightweight grid owns SET rendering and input; all edits remain
// deferred to the existing display-event transaction boundary.
void SetupGrid::reset(){
    owner_.setup_cursor_.reset();owner_.setup_delta_=0;owner_.setup_select_=false;
    pressed_=neptun_a05::SetupCursor::count;armed_=false;set_dirty();
}
void SetupGrid::choose(unsigned i){
    if(owner_.setup_cursor_.select(i)){
        owner_.setup_delta_=0;owner_.setup_select_=false;
        set_dirty();
    }
}
bool SetupGrid::on_key(const KeyEvent e){
    if(e==KeyEvent::Select){owner_.setup_select_=true;return true;}
    auto& c=owner_.setup_cursor_;
    if(e==KeyEvent::Left||e==KeyEvent::Right){choose(c.next(e==KeyEvent::Left?-1:1));return true;}
    if(e==KeyEvent::Up||e==KeyEvent::Down){
        const auto n=c.vertical(e==KeyEvent::Up?-1:1);
        if(n==neptun_a05::SetupCursor::count)return false;
        choose(n);return true;
    }
    return false;
}
bool SetupGrid::on_encoder(const EncoderEvent e){if(owner_.setup_&&!owner_.plot.keypad_active())accumulate_delta(owner_.setup_delta_,e);return true;}
bool SetupGrid::on_touch(const TouchEvent e){
    using C=neptun_a05::SetupCursor;
    const auto r=screen_rect();
    const unsigned hit=C::hit(e.point.x()-r.left(),e.point.y()-r.top()-16);
    if(e.type==TouchEvent::Type::Start){
        pressed_=hit;armed_=hit<C::count&&hit==owner_.setup_cursor_.index&&has_focus();
        if(hit<C::count){choose(hit);focus();return true;}
        return false;
    }
    if(pressed_>=C::count)return false;
    if(hit!=pressed_)armed_=false;
    if(e.type==TouchEvent::Type::End){
        if(armed_)owner_.setup_select_=true;
        pressed_=C::count;armed_=false;
    }
    return true;
}
F10E_UI_ATTR void SetupGrid::paint(Painter& p){
    using C=neptun_a05::SetupCursor;
    const auto r=screen_rect();const int x=r.left(),y=r.top();
    const auto& o=owner_;const auto& c=o.channel_;
    const Style& label=pal::quick_style[0];
    const Style& value=pal::header_style[1];
    const Style& active=pal::quick_style[3];
    p.fill_rectangle(r,pal::bg);
    neptun_export::Line l;
    l.str("F17.9f SET RBW ");l.u32((neptun_config::enbw_millihz(o.hold_?o.captured_config_:c)+500u)/1000u);l.str(" Hz");
    draw_text(p,x,y,label,l.data,l.len);
    for(unsigned i=0;i<C::count;++i){
        const unsigned id=C::field_at(i);
        const int left=x+(C::right(i)?116:0),top=y+16+int(C::row(i))*16;
        const int vx=left+(C::pair(i)?64:144),vw=C::pair(i)?52:88;
        draw_literal(p,Point{left,top},label,neptun_a05::setup_label(i));
        l.len=0;
        const char* literal=nullptr;
        const unsigned bit=neptun_a05::marker_bit(id);
        if(id==4||bit)literal=(id==4?c.amp:bool(o.markers_.mode&bit))?"ON":"OFF";
        else if(id==5)literal=c.hann==0?"RECT":c.hann==1?"HANN":"FLAT TOP";
        else if(id==6||id==10)l.u32(id==6?c.average:neptun_config::fft_size(c));
        else if(id==25)literal=o.plot.waterfall_classic()?"CLASSIC":"NEPTUN";
        else if(id==11){if(o.plot.manual_cal.enabled())l.s32(o.plot.manual_cal.offset);else literal="OFF";}
        else literal="--";
        if(literal)l.str(literal);
        const bool selected=i==o.setup_cursor_.index&&has_focus();
        if(selected)fill_rect(p,vx,top,vw,16,pal::selection);
        draw_text(p,vx,top,selected?active:value,l.data,l.len);
    }
}
static F10E_STORAGE_ATTR unsigned csv_neighbor(unsigned anchor,int direction,bool include,uint16_t& date);
void M4LabView::setup_open(){
    if(state_==LabState::Error)return;
    stop_live();if(!storage_idle())return;
    flush_settings();setup_=true;csv_direction_=0;plot.clear_quick();setup_grid.reset();
    text_literal(setup_result,"WF: screen -80..0dBFS");
    setup_refresh();visibility();setup_grid.focus();
}
F10E_UI_ATTR void M4LabView::invalidate_measurement(const neptun_config::Channel& c){
    captured_valid_=false;plot.set_channel(c);speed_.reset();plot.message(2,{});
}
F10E_UI_ATTR void M4LabView::start_storage(const char* status){
    if(archive_menu_)archive_menu(false);
    if(setup_){setup_=false;visibility();}else sync_run_button();
    set_messages(status,"");
    if(storage_job_!=StorageJob::ReadCompare&&storage_job_!=StorageJob::ProjectHold&&storage_job_!=StorageJob::ProjectRef)start_button.focus();
}
F10E_UI_ATTR void M4LabView::setup_refresh(){
    plot.set_quick_channel(channel_);plot.set_markers(markers_);setup_grid.set_dirty();
}
void M4LabView::setup_close(){
    if(!setup_)return;
    setup_=false;setup_grid.reset();flush_settings();refresh_reference();
    plot.invalidate();visibility();start_button.focus();
}
F10E_UI_ATTR void M4LabView::edit_setup(int d,bool select,int32_t number){
    if(!setup_||live_running_||record_open_||state_==LabState::Error)return;
    const unsigned id=setup_cursor_.field();
    if(id==25){if(d||select){plot.toggle_waterfall_palette();setup_grid.set_dirty();}return;}
    if(id==11){
        auto& cal=plot.manual_cal;
        if(cal.edit(d,select))plot.invalidate();
        text_literal(setup_result,cal.enabled()?"dBm~ MANUAL / SESSION":"RAW dBFS / SELECT ON");
        setup_grid.set_dirty();return;
    }
    if(hold_&&!neptun_a05::marker_bit(id)){text_literal(setup_result,"START LIVE TO EDIT RF");return;}
    auto c=channel_;auto ref=reference_;auto m=markers_;
    if(!neptun_a05::edit_setup_value(c,ref,m,id,d,select,number)){text_literal(setup_result,"INVALID / REF RANGE");return;}
    if(!neptun_config::same_settings(c,channel_)||!neptun_cal::same(ref,reference_)){
        invalidate_measurement(c);
    }
    copy_view(channel_,markers_,c,m);reference_=ref;
    mark_settings_dirty();
    text_literal(setup_result,"RF OFF / EDIT");setup_refresh();
}
// Share the exact filename template and formatting between save and browse.
static constexpr char16_t csv_path_template[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.csv_path"),used))=u"/NEPTUN/MEASUREMENTS/K8_0000.csv";
static F10E_STORAGE_ATTR void csv_filename(char16_t* path,unsigned n,unsigned kind=0){
    std::memcpy(path,csv_path_template,sizeof(csv_path_template));
    char digits[4];neptun_mk::fixed_decimal(digits,4,n);
    for(unsigned i=0;i<4;++i)path[24+i]=char16_t(digits[i]);
    if(kind){path[29]=kind==1?u'r':kind==2?u't':u'n';path[30]=kind==1?u'a':kind==2?u'm':u'e';path[31]=kind==2?u'p':u'w';}
}
static F10E_STORAGE_ATTR FRESULT open_csv_file(FIL& file,unsigned n,unsigned kind,BYTE mode){
    char16_t path[sizeof(csv_path_template)/sizeof(char16_t)];csv_filename(path,n,kind);
    return f_open(&file,reinterpret_cast<const TCHAR*>(path),mode);
}
// CSV export is published only after the owned staging file is synced
// and closed. FatFs f_rename refuses an existing destination.
static F10E_STORAGE_ATTR FRESULT publish_csv_file(unsigned n,bool complete){
    char16_t stage[sizeof(csv_path_template)/sizeof(char16_t)],file[sizeof(csv_path_template)/sizeof(char16_t)];
    csv_filename(stage,n,3);
    if(!complete)return f_unlink(reinterpret_cast<const TCHAR*>(stage));
    csv_filename(file,n,0);
    return f_rename(reinterpret_cast<const TCHAR*>(stage),reinterpret_cast<const TCHAR*>(file));
}
// Session-owned scratch only. Never overwrite a CSV, RAW or prior cache.
F10E_STORAGE_ATTR void M4LabView::remove_archive(unsigned& number){
    if(number>=neptun_a05::csv_none)return;
    char16_t path[sizeof(csv_path_template)/sizeof(char16_t)];csv_filename(path,number,2);
    f_unlink(reinterpret_cast<const TCHAR*>(path));number=neptun_a05::csv_none;
}
F10E_STORAGE_ATTR void M4LabView::discard_candidate(){
    if(archive_write_){f_close(&buffers_.record_file);archive_write_=false;}
    remove_archive(archive_candidate_);
}
F10E_STORAGE_ATTR void M4LabView::discard_archive(){
    archive_ready_=archive_parser_ready_=false;discard_candidate();remove_archive(archive_no_);
}
F10E_STORAGE_ATTR bool M4LabView::make_archive(unsigned n){
    discard_candidate();archive_rows_=0;
    for(unsigned i=0;i<128;++i){
        const unsigned candidate=(n+i)%10000u;
        if(candidate==archive_no_)continue; // Never reopen the committed file.
        const auto rc=open_csv_file(buffers_.record_file,candidate,2,FA_WRITE|FA_CREATE_NEW);
        if(rc==FR_OK){archive_candidate_=candidate;archive_write_=true;return true;}
        if(rc!=FR_EXIST)return false;
    }
    return false;
}
F10E_STORAGE_ATTR bool M4LabView::cache_rows(const uint8_t* data,unsigned n,bool last){
    auto& block=buffers_.archive_block;
    constexpr unsigned size=neptun_a05::archive_block_size;
    if(!archive_write_)return false;
    unsigned offset=archive_rows_%size;
    while(n||(last&&offset)){
        const unsigned room=size-offset,take=n<room?n:room;
        if(take){std::memcpy(block.bins+offset,data,take);data+=take;n-=take;archive_rows_+=take;offset+=take;}
        if(offset<size){
            if(!last)break;
            std::memset(block.bins+offset,0,size-offset);
        }
        block.digest=block.hash((archive_rows_-1u)/size);
        if(!write_exact(&buffers_.record_file,&block,sizeof(block)))return false;
        offset=0;
    }
    return true;
}
// Invoke the existing synchronous message only while RF is disabled. A valid
// response acknowledges quiescence even when the parser rejects its input.
__attribute__((noipa)) bool M4LabView::csv_rpc(neptun_csv_wire::Packet& p,unsigned op,const uint8_t* data,unsigned length){
    if(!owned_||!live_quiet_||rx_enabled_||live_running_||record_open_||csv_request_==UINT32_MAX||length>neptun_csv_wire::capacity||live_block_reason())return false;
    p.seq=++csv_request_;p.op=uint8_t(op);p.n=uint8_t(length);
    if(data!=p.data)for(unsigned i=0;i<length;++i)p.data[i]=data[i];
    if(!neptun_csv_wire::write(shared_memory.bb_data.data,p,false))return false;
    live_quiet_=false;baseband::spectrum_streaming_start();
    live_quiet_=shared_memory.baseband_ready&&shared_memory.baseband_message==nullptr&&
        !shared_memory.m4_panic_msg[0]&&shared_memory.bb_data.data[neptun_csv_wire::tag]==0&&
        neptun_csv_wire::read(shared_memory.bb_data.data,p,true)&&p.seq==csv_request_&&p.op==op&&p.n&&p.data[0]<=1;
    return live_quiet_&&p.data[0]==1;
}
// Search filenames only, not payloads. Directory order and gaps are irrelevant.
static F10E_STORAGE_ATTR unsigned csv_neighbor(unsigned anchor,int direction,bool include,uint16_t& date){
    DIR dir{};FILINFO info{};
    if(f_opendir(&dir,reinterpret_cast<const TCHAR*>(u"/NEPTUN/MEASUREMENTS"))!=FR_OK)return neptun_a05::csv_off+1u;
    neptun_a05::CsvChoice choice{anchor,direction,include};
    FRESULT rc;
    while((rc=f_readdir(&dir,&info))==FR_OK&&info.fname[0]){
        if(!(info.fattrib&AM_DIR)){
            const auto before=choice.result();choice.add(neptun_a05::csv_index(info.fname));
            if(choice.result()!=before)date=info.fdate;
        }
    }
    const auto closed=f_closedir(&dir);
    return rc==FR_OK&&closed==FR_OK?choice.result():neptun_a05::csv_off+1u;
}
void M4LabView::browse_csv(int direction){
    using namespace neptun_a05;
    if(!archive_menu_){archive_menu(true);csv_direction_=direction;return;}
    if(record_open_||state_==LabState::Error||storage_job_!=StorageJob::Idle){csv_status("CSV BUSY");return;}
    if(live_running_&&(pending_||!live_quiet_))return;
    unsigned n=csv_pending_.active()?csv_pending_.number:csv_off;
    uint16_t date=0;csv_auto_=0;
    // Each actual encoder step advances the choice; faults are not REF OFF.
    for(int steps=direction;steps;steps+=steps>0?-1:1){
        const auto anchor=n;
        const auto nearest=csv_neighbor(anchor<csv_none?anchor:direction<0?9999u:0u,direction,anchor>=csv_none,date);
        if(nearest>=csv_none){
            // Listing failure is not a REF OFF action. Keep the old reference;
            // offer only a clearly labelled OFF command until listing recovers.
            csv_pending_.number=saved_trace_.valid?csv_off:csv_none;
            if(saved_trace_.valid)setup_button.set_text("OFF");
            csv_status(nearest>csv_off?"SD DIR ERR":"NO CSV FILES");return;
        }
        n=csv_with_off(anchor,direction,nearest);
    }
    csv_pending_.number=n;
    if(n<csv_none){
        char label[]="K8_0000.csv ----/--/--";
        neptun_mk::fixed_decimal(label+3,4,n);
        if(date){
            neptun_mk::fixed_decimal(label+12,4,1980u+(date>>9));
            neptun_mk::fixed_decimal(label+17,2,(date>>5)&15u);
            neptun_mk::fixed_decimal(label+20,2,date&31u);
        }
        csv_status(label);
    }else csv_status("REF OFF");
    setup_button.set_text(n==csv_off?"OFF":live_running_?"REF":"OPEN");
}
__attribute__((noipa)) void M4LabView::stage_view(const neptun_config::Channel& c,const neptun_a05::Markers& m){
    copy_view(target_view_,target_markers_,c,m);
}
__attribute__((noipa)) void M4LabView::adopt_target_view(){
    copy_view(channel_,markers_,target_view_,target_markers_);
}
__attribute__((noipa)) void M4LabView::attach_saved_reference(){
    plot.reference_trace(&saved_trace_,csv_loaded_no_,!live_running_&&!resume_after_storage_);
}
__attribute__((noipa)) void M4LabView::mark_settings_dirty(){
    settings_pending_=true;settings_changed_=chTimeNow();
}
void M4LabView::refresh_reference(){
    if(!saved_trace_.valid)return;
    if(!saved_trace_.view_matches(channel_)){
        if(archive_ready_)project_reference(channel_,markers_,live_running_);
        else set_note("RESELECT CSV");
    }else if(!plot.has_reference())attach_saved_reference();
}
F10E_STORAGE_ATTR void M4LabView::archive_open_error(const char* why,bool opened){
    if(opened&&f_close(&buffers_.cache_input)!=FR_OK)why="CSV CLOSE ERROR";
    if(resume_after_storage_){resume_after_storage_=false;measure_live(false,true);}
    csv_status(why);
}
F10E_STORAGE_ATTR bool M4LabView::retire_for_archive(bool resume){
    resume_after_storage_=resume||live_running_;
    if(live_running_)stop_live(false);
    if(storage_idle())return true;
    resume_after_storage_=false;return false;
}
F10E_STORAGE_ATTR bool M4LabView::begin_archive_job(StorageJob job,const neptun_config::Channel& c,neptun_csv_wire::Packet& packet){
    auto& incoming=*::new(static_cast<void*>(&buffers_.scratch.incoming)) neptun_a05::SavedTrace{};
    const bool implicit=job==StorageJob::ReadCompare&&!resume_after_storage_;
    if(!implicit)incoming.set_view(c.start_khz,c.stop_khz);
    storage_job_=job;
    neptun_spectrum::put32(packet.data,c.start_khz);neptun_spectrum::put32(packet.data+4,c.stop_khz);
    if(!csv_rpc(packet,job==StorageJob::ReadCompare?neptun_csv_wire::Begin:neptun_csv_wire::View,packet.data,implicit?0:8)){
        finish_storage(false);return false;
    }
    return true;
}
F10E_STORAGE_ATTR bool M4LabView::open_csv(unsigned n){
    if(storage_job_!=StorageJob::Idle||record_open_||state_==LabState::Error){csv_status("CSV BUSY");return false;}
    if(n==neptun_a05::csv_off){archive_ready_=false;if(storage_idle())discard_archive();saved_trace_.reset();plot.reference_trace(nullptr);csv_status("REF NONE");return true;}
    if(n>=neptun_a05::csv_none){csv_status("CHOOSE CSV");return false;}
    if(!retire_for_archive(false)){csv_status("CSV BUSY");return false;}
    const auto rc=open_csv_file(buffers_.cache_input,n,0,FA_READ);
    if(rc!=FR_OK){archive_open_error("CSV OPEN ERROR",false);return false;}
    csv_open_no_=uint16_t(n);
    if(!f_size(&buffers_.cache_input)||f_size(&buffers_.cache_input)>710u*2048u*96u+8192u){
        archive_open_error("CSV INVALID / SIZE",true);return false;
    }
    if(const auto* why=live_block_reason()){archive_open_error(why,true);return false;}
    if(!make_archive(n)){
        archive_open_error("CACHE CREATE ERROR",true);return false;
    }
    ensure_image();archive_parser_ready_=false;neptun_csv_wire::Packet packet{};
    if(!begin_archive_job(StorageJob::ReadCompare,channel_,packet))return false;
    start_storage("CSV READ / RF OFF");return true;
}
// Projection still uses the pinned M4 service. The committed file and
// reference survive parser errors; an explicit re-open rebuilds the parser.
F10E_STORAGE_ATTR bool M4LabView::project_cached(const neptun_config::Channel& c){
    neptun_csv_wire::Packet packet{};
    if(!begin_archive_job(StorageJob::ProjectRef,c,packet))return false;
    if(packet.n==1){finish_storage(true);return true;}
    if(packet.n!=9){finish_storage(false,"VIEW INVALID");return false;}
    archive_pos_=neptun_spectrum::get32(packet.data+1);archive_end_=neptun_spectrum::get32(packet.data+5);
    constexpr unsigned size=neptun_a05::archive_block_size;
    if(archive_no_>=neptun_a05::csv_none||archive_pos_%size||archive_pos_>=archive_end_||archive_end_>committed_rows_){finish_storage(false,"VIEW RANGE");return false;}
    auto& file=buffers_.cache_input;
    archive_read_=open_csv_file(file,archive_no_,2,FA_READ)==FR_OK;
    if(!archive_read_){finish_storage(false,"CACHE OPEN ERR");return false;}
    if(f_size(&file)!=(committed_rows_+size-1u)/size*sizeof(neptun_a05::ArchiveBlock)||
       f_lseek(&file,archive_pos_/size*sizeof(neptun_a05::ArchiveBlock))!=FR_OK){finish_storage(false,"CACHE SIZE/SEEK");return false;}
    start_storage("VIEW / RF OFF");return true;
}
F10E_STORAGE_ATTR void M4LabView::project_reference(const neptun_config::Channel& c,const neptun_a05::Markers& m,bool resume){
    if(!archive_ready_||storage_job_!=StorageJob::Idle||record_open_||state_==LabState::Error){set_note("REF NOT READY");return;}
    if(!archive_parser_ready_){csv_pending_.number=csv_loaded_no_;csv_auto_=false;set_note("REOPEN REF");return;}
    if(hold_&&(c.start_khz<captured_config_.start_khz||c.stop_khz>captured_config_.stop_khz)){set_note("HOLD OUTSIDE CAPTURE");return;}
    if(!retire_for_archive(resume)){set_note("REF BUSY");return;}
    stage_view(c,m);staged_ref_.valid=false;
    project_cached(c);
}
bool M4LabView::publish_hold(){
    auto& incoming=buffers_.scratch.incoming;incoming.valid=true;
    if(!plot.restore_hold(incoming,target_view_))return false;
    adopt_target_view();plot.set_markers(markers_);
    if(staged_ref_.valid){saved_trace_=staged_ref_;staged_ref_.valid=false;attach_saved_reference();}
    else if(saved_trace_.valid&&!saved_trace_.view_matches(channel_))plot.reference_trace(nullptr);
    set_messages("HOLD / RF OFF","");return true;
}
F10E_STORAGE_ATTR void M4LabView::hold_error(const char* note){
    staged_ref_.valid=false;buffers_.scratch.output[0]=0;set_note(note);
}
F10E_STORAGE_ATTR void M4LabView::project_hold(const neptun_config::Channel& c,const neptun_a05::Markers& m){
    if(!hold_||!captured_valid_||!storage_idle()){staged_ref_.valid=false;return;}
    if(c.start_khz<captured_config_.start_khz||c.stop_khz>captured_config_.stop_khz||!neptun_config::valid_request(c)){
        staged_ref_.valid=false;set_note("HOLD OUTSIDE CAPTURE");return;
    }
    stage_view(c,m);
    auto& incoming=*::new(static_cast<void*>(&buffers_.scratch.incoming)) neptun_a05::SavedTrace{};
    incoming.clear_levels();incoming.config=captured_config_;incoming.grid=grid_;
    incoming.rate=neptun_config::sample_rate(captured_config_);incoming.set_view(c.start_khz,c.stop_khz);
    if(!neptun_config::wide(captured_config_)){
        const bool ok=incoming.project_tile(0,buffers_.captured_bins,grid_.fft)&&publish_hold();
        if(!ok)hold_error("HOLD INVALID");else buffers_.scratch.output[0]=0;return;
    }
    if(hold_raw_no_>=neptun_a05::csv_none){hold_error("HOLD NO CACHE");return;}
    auto& file=buffers_.cache_input;
    if(!open_hold_raw()){hold_error("HOLD CACHE INVALID");return;}
    const unsigned stride=sizeof(neptun_export::CacheTile)+grid_.fft;
    bool ok=true;
    export_index_=0;project_end_=unsigned(grid_.count);
    neptun_khz::Tile tile{};
    const int32_t lo=int32_t(c.start_khz*2u),hi=int32_t(c.stop_khz*2u);
    while(ok&&export_index_<project_end_&&grid_.tile(export_index_,tile)&&tile.center2+int32_t(grid_.width)<=lo)++export_index_;
    while(ok&&project_end_>export_index_&&grid_.tile(project_end_-1u,tile)&&tile.center2-int32_t(grid_.width)>=hi)--project_end_;
    ok=ok&&export_index_<project_end_&&f_lseek(&file,sizeof(neptun_export::CacheHeader)+export_index_*stride)==FR_OK;
    if(!ok){f_close(&file);hold_error("HOLD CACHE INVALID");return;}
    project_seq_=0;storage_job_=StorageJob::ProjectHold;start_storage("HOLD VIEW / RF OFF");
}

F10E_STORAGE_ATTR bool M4LabView::open_hold_raw(){
    auto& file=buffers_.cache_input;
    if(open_csv_file(file,hold_raw_no_,1,FA_READ)!=FR_OK)return false;
    neptun_export::CacheHeader got,want;want.set(captured_config_,unsigned(grid_.count));
    const bool ok=f_size(&file)==sizeof(got)+grid_.count*(sizeof(neptun_export::CacheTile)+grid_.fft)&&
        read_exact(file,&got,sizeof(got))&&got.matches(want);
    if(!ok)f_close(&file);
    return ok;
}
bool M4LabView::export_cache(){
    if(rx_enabled_||live_running_||pending_||!live_quiet_||record_open_||storage_job_!=StorageJob::Idle||!open_hold_raw()){csv_status("HOLD NO CACHE");return false;}
    storage_job_=StorageJob::Wide;export_index_=0;
    const auto exists=open_csv_file(buffers_.record_file,csv_file_no_,0,FA_READ);
    if(exists==FR_OK){
        const bool closed=f_close(&buffers_.record_file)==FR_OK;
        finish_storage(false,closed?"CSV ALREADY EXISTS":"CSV CLOSE ERROR");return false;
    }
    if(exists!=FR_NO_FILE){finish_storage(false,"CSV OPEN ERROR");return false;}
    const auto rc=open_csv_file(buffers_.record_file,csv_file_no_,3,FA_WRITE|FA_CREATE_NEW);
    record_open_=rc==FR_OK;
    if(!record_open_){finish_storage(false,rc==FR_EXIST?"CSV TEMP EXISTS":"CSV CREATE ERROR");return false;}
    bool ok=record_open_;
    FileSink sink{&buffers_.record_file,buffers_.scratch.output};
    if(ok)ok=recording_.begin(sink,captured_config_,neptun_config::sample_rate(captured_config_))&&sink.flush();
    if(!ok){finish_storage(false);return false;}
    sync_run_button();set_messages("CSV EXPORT / RF OFF","");return true;
}
F10E_STORAGE_ATTR bool M4LabView::read_hold_tile(unsigned n){
    auto& tile=buffers_.export_tile;
    return read_exact(buffers_.cache_input,&tile,sizeof(tile))&&
        read_exact(buffers_.cache_input,buffers_.captured_bins,n)&&tile.valid(export_index_,buffers_.captured_bins,n);
}
F10E_STORAGE_ATTR void M4LabView::storage_progress(const char* label,unsigned pct){
    neptun_export::Line l;l.str(label);l.u32(pct);l.ch('%');plot.message(1,std::string_view{l.data,l.len});
}
F10E_STORAGE_ATTR void M4LabView::storage_step(){
    const auto job=storage_job_;
    if(job==StorageJob::Idle)return;
    const bool reading=job==StorageJob::ReadCompare;
    const unsigned export_count=grid_.count;
    const auto started=chTimeNow();
    FileSink sink{&buffers_.record_file,buffers_.scratch.output};
    for(unsigned pass=0;pass<64u;++pass){
        if(job==StorageJob::ProjectHold){
            const unsigned n=grid_.fft;auto& tile=buffers_.export_tile;
            if(!read_hold_tile(n)||
                (project_seq_&&(project_seq_==UINT32_MAX||tile.seq!=project_seq_+1u))||
                !buffers_.scratch.incoming.project_tile(export_index_,buffers_.captured_bins,n)){finish_storage(false);return;}
            project_seq_=tile.seq;if(++export_index_==project_end_){finish_storage(true);return;}
        }else if(job==StorageJob::ProjectRef){
            constexpr unsigned size=neptun_a05::archive_block_size;
            auto& block=buffers_.archive_block;
            if(!read_exact(buffers_.cache_input,&block,sizeof(block))||block.digest!=block.hash(archive_pos_/size)){finish_storage(false,"CACHE READ/CRC");return;}
            neptun_csv_wire::Packet packet{};neptun_spectrum::put32(packet.data,archive_pos_);
            const unsigned n=archive_end_-archive_pos_<size?archive_end_-archive_pos_:size;
            std::memcpy(packet.data+4,block.bins,n);
            if(!csv_rpc(packet,neptun_csv_wire::Load,packet.data,n+4)){finish_storage(false,"CACHE DATA ERR");return;}
            archive_pos_+=n;if(archive_pos_==archive_end_){finish_storage(true);return;}
        }else if(reading){
            neptun_csv_wire::Packet packet{};UINT n=0;
            if(f_read(&buffers_.cache_input,packet.data,sizeof packet.data,&n)!=FR_OK){finish_storage(false,"CSV READ ERROR");return;}
            if(!n){finish_storage(true);return;}
            if(!csv_rpc(packet,neptun_csv_wire::Feed,packet.data,n)||!cache_rows(packet.data+1,packet.n-1u)){finish_storage(false,"CSV/CACHE ERR");return;}
        }else{
            const unsigned n=grid_.fft;
            bool ok=true;
            if(job==StorageJob::Wide){
                ok=recording_.partial()||read_hold_tile(n);
            }
            if(ok)ok=recording_.append(sink,export_index_,buffers_.captured_bins,n,
                job==StorageJob::Wide?buffers_.export_tile.seq:captured_.seq,
                job==StorageJob::Wide?buffers_.export_tile.tick:captured_.tick,64);
            if(ok&&!recording_.partial())++export_index_;
            if(!ok){finish_storage(false);return;}
            if(export_index_>=export_count){
                finish_storage(sink.flush());return;
            }
        }
        if(chTimeNow()-started>=MS2ST(8))break;
    }
    if(job==StorageJob::ProjectRef){storage_progress("VIEW ",archive_pos_*100u/archive_end_);return;}
    if(job==StorageJob::ProjectHold)return;
    if(!reading&&!sink.flush()){finish_storage(false);return;}
    const unsigned pct=reading?unsigned(f_tell(&buffers_.cache_input))/(unsigned(f_size(&buffers_.cache_input))/100u+1u):
        (job==StorageJob::Narrow?recording_.partial_rows()*100u/grid_.fft:export_index_*100u/export_count);
    storage_progress("CSV ",pct);
}
F10E_STORAGE_ATTR void M4LabView::finish_storage(bool ok,const char* reason){
    const auto job=storage_job_;
    if(job==StorageJob::Idle)return;
    const bool reading=job==StorageJob::ReadCompare,projecting=job==StorageJob::ProjectRef;
    if(job!=StorageJob::Narrow&&(!projecting||archive_read_)){const auto closed=f_close(&buffers_.cache_input);if(closed!=FR_OK){ok=false;reason="CSV CLOSE ERROR";}}
    archive_read_=false;
    if(job==StorageJob::ProjectHold){
        storage_job_=StorageJob::Idle;
        if(ok)ok=publish_hold();
        buffers_.scratch.output[0]=0;csv_direction_=setup_delta_=0;setup_select_=false;sync_run_button();
        if(!ok){staged_ref_.valid=false;set_note(reason?reason:"HOLD CACHE INVALID");}
        return;
    }
    if(reading||projecting){
        auto& incoming=buffers_.scratch.incoming;
        using namespace neptun_csv_wire;
        Packet packet{};
        if(ok){
            ok=(!reading||(csv_rpc(packet,Finish)&&packet.n==5&&neptun_spectrum::get32(packet.data+1)==archive_rows_))&&csv_rpc(packet,Meta)&&decode_meta(incoming,packet);
            for(uint8_t page=0;ok&&page_size(page);++page)
                ok=csv_rpc(packet,Page,&page,1)&&decode_page(incoming,packet,page);
        }
        if(reading){
            if(ok)ok=cache_rows(nullptr,0,true);
            if(archive_write_){const bool closed=sync_close(buffers_.record_file);archive_write_=false;if(!closed){ok=false;reason="CACHE SYNC/CLOSE";archive_candidate_=neptun_a05::csv_none;}}
        }
        if(!ok&&owned_&&live_quiet_&&csv_request_)csv_rpc(packet,Abort);
        if(owned_&&!live_quiet_){archive_parser_ready_=false;discard_candidate();buffers_.scratch.output[0]=0;storage_job_=StorageJob::Idle;live_fault();return;}
        const bool replacing=reading&&archive_candidate_<neptun_a05::csv_none;
        if(ok){
            incoming.valid=true;
            ok=incoming.view_matches(projecting?target_view_:resume_after_storage_?channel_:incoming.config);
            if(ok){
                if(projecting&&hold_&&(channel_.start_khz!=target_view_.start_khz||channel_.stop_khz!=target_view_.stop_khz)){
                    staged_ref_=incoming;
                    buffers_.scratch.output[0]=0;storage_job_=StorageJob::Idle;
                    resume_after_storage_=false;sync_run_button();project_hold(target_view_,target_markers_);return;
                }
                // No public mutation before the final fully checked result.
                if(replacing&&!resume_after_storage_){
                    hold_=false;captured_valid_=false;hold_raw_no_=neptun_a05::csv_none;
                    auto c=channel_;c.start_khz=incoming.config.start_khz;c.stop_khz=incoming.config.stop_khz;
                    neptun_khz::preserve_screen_markers(channel_,c,markers_);channel_=c;
                    plot.set_channel(channel_);plot.set_markers(markers_);
                }else if(projecting&&!hold_&&!neptun_config::same_settings(channel_,target_view_)){
                    adopt_target_view();invalidate_measurement(channel_);plot.set_markers(markers_);mark_settings_dirty();
                }
                saved_trace_=incoming;
                if(replacing){
                    remove_archive(archive_no_);archive_no_=archive_candidate_;archive_candidate_=neptun_a05::csv_none;
                    archive_ready_=archive_parser_ready_=true;committed_rows_=archive_rows_;csv_loaded_no_=csv_open_no_;
                }
                attach_saved_reference();
            }
        }
        if(!ok){
            archive_parser_ready_=false;
            if(reading){csv_pending_.number=csv_open_no_;csv_auto_=false;}
            discard_candidate();
        }
        // Read-stage object is trivially destructible. Array assignment
        // activates the output scratch before another write operation.
        buffers_.scratch.output[0]=0;
    }else{
        if(ok&&(job==StorageJob::Wide||job==StorageJob::Narrow)){
            FileSink sink{&buffers_.record_file,buffers_.scratch.output};
            ok=recording_.finish(sink,job==StorageJob::Wide||captured_diag_.model_ok)&&sink.flush();
        }
        const bool staged=record_open_;
        const bool closed=close_record();ok=ok&&closed;
        if(staged&&!closed)reason="CSV CLOSE ERR";
        if(staged&&closed){
            const auto rc=publish_csv_file(csv_file_no_,ok);
            if(rc!=FR_OK){reason=ok?"CSV RENAME ERR":"CSV TEMP LEFT";ok=false;}
        }
    }
    storage_job_=StorageJob::Idle;
    plot.clear_quick();csv_direction_=setup_delta_=0;setup_select_=false;sync_run_button();
    const bool resume=resume_after_storage_;resume_after_storage_=false;
    if(!ok)plot.fail_wait();
    if(resume&&ok)measure_live(!reading&&!projecting,reading);
    else if(resume&&!ok&&(reading||projecting)&&state_!=LabState::Error)measure_live(false,true);
    if(!ok)set_messages(reason?reason:reading||projecting?"CSV READ ERR":"CSV INCOMPLETE","");
    else if(reading||projecting)set_messages("","");
    else csv_file_note();
    if(setup_)setup_grid.focus();
    else if(!reading&&!projecting)start_button.focus();
}
F10E_STORAGE_ATTR void M4LabView::save_measurement(){
    const bool wide=neptun_config::wide(hold_?captured_config_:channel_);
    if(!storage_idle()||(!wide&&!captured_valid_)||
       (wide&&!hold_&&!resume_after_storage_&&!hold_capture_)||(!hold_&&!valid_live_request())){
        csv_status("NO CURRENT FRAME");return;
    }
    if(wide&&hold_){
        if(!captured_valid_||hold_raw_no_>=neptun_a05::csv_none){csv_status("HOLD NO CACHE");return;}
        csv_file_no_=hold_raw_no_;
        export_cache(); // report the precise cache/create/export failure in that path.
        return;
    }
    // Explicit operator SAVE only. FA_CREATE_NEW never truncates an existing path.
    if(!ensure_dir(u"/NEPTUN")||!ensure_dir(u"/NEPTUN/MEASUREMENTS")){csv_status("SD DIR ERROR");return;}
    FRESULT rc=FR_EXIST;
    // Bounded collision search; every open is exclusive.
    for(unsigned attempt=0;attempt<128&&file_no_<10000u;++attempt,++file_no_){
        const auto exists=open_csv_file(buffers_.record_file,file_no_,0,FA_READ);
        if(exists==FR_OK){if(f_close(&buffers_.record_file)!=FR_OK){csv_status("SD CLOSE ERROR");return;}continue;}
        if(exists!=FR_NO_FILE){csv_status("SD OPEN ERROR");return;}
        rc=open_csv_file(buffers_.record_file,file_no_,wide?1u:3u,FA_WRITE|FA_CREATE_NEW);
        if(rc!=FR_EXIST)break;
    }
    if(rc!=FR_OK){csv_status(rc==FR_EXIST?"NAME LIMIT / RETRY":"SD OPEN ERROR");return;}
    csv_file_no_=file_no_;++file_no_;record_open_=true;
    if(wide){
        if(setup_){setup_=false;visibility();}measure_live();
        if(!live_running_){close_record();hold_capture_=resume_after_storage_=false;csv_status("CSV START ERROR");}
        return;
    }
    storage_job_=StorageJob::Narrow;export_index_=0;
    FileSink sink{&buffers_.record_file,buffers_.scratch.output};
    neptun_khz::CsvDiag diag{};diag.d=captured_diag_;
    if(!recording_.begin(sink,captured_config_,neptun_config::sample_rate(captured_config_),diag)||!sink.flush()){finish_storage(false);return;}
    start_storage("CSV EXPORT / RF OFF");
}
F10E_STORAGE_ATTR void M4LabView::csv_file_note(){
    char label[]="SAVED K8_0000.csv";
    neptun_mk::fixed_decimal(label+9,4,csv_file_no_);
    csv_status(label);
}

bool M4LabView::channel_empty() const {
    return neptun_spectrum::empty(shared_memory.bb_data.data);
}
F10E_UI_ATTR void M4LabView::show_speed(){
    const auto ms=speed_.complete(chTimeNow());
    if(!ms)return;
    const auto span=channel_.stop_khz-channel_.start_khz;
    neptun_export::Line l;l.str("SWT ");l.u32(ms<100000u?ms:ms/1000u);l.str(ms<100000u?"ms ":"s ");
    if(span>=ms){l.u32(span/ms);l.str("MHz/s");}
    else{l.u32(span*1000u/ms);l.str("kHz/s");}
    plot.message(2,std::string_view{l.data,l.len});
}
F10E_UI_ATTR void M4LabView::show_frame(uint32_t fft_ticks){
    plot.waterfall_frame();
    if(seq_!=UINT32_MAX)++seq_;
    (void)fft_ticks; // Diagnostics retained in counters; not displayed in SET.
}
void M4LabView::shutdown_owned(){
    cancel_csv();resume_after_storage_=false;hold_capture_=false;
    if(storage_job_!=StorageJob::Idle)finish_storage(false);
    disable_live_radio();
    if(!owned_||live_quiet_)discard_archive();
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
void M4LabView::start(){const bool was_hold=hold_;measure_live();if(was_hold&&live_running_){mark_settings_dirty();}refresh_reference();}
void M4LabView::stop(){
    const bool recording=record_open_,wide=neptun_config::wide(channel_);
    stop_live();flush_settings();
    if(recording||!storage_idle())return;
    if(wide){hold_capture_=true;save_measurement();if(!live_running_)hold_capture_=false;}
    else if(captured_valid_){hold_=true;set_messages("HOLD / RF OFF","");}
    else set_note("HOLD NO FRAME");
}
void M4LabView::full_snapshot(){
    if(setup_||state_==LabState::Error||record_open_||!storage_idle()){set_note("FULL: STOP");return;}
    const auto* bounds=view_bounds();
    if(!bounds||(hold_&&!captured_valid_)){set_note("FULL: NO VIEW");return;}
    auto c=channel_;auto m=markers_;c.start_khz=bounds->start_khz;c.stop_khz=bounds->stop_khz;
    if(c.start_khz==channel_.start_khz&&c.stop_khz==channel_.stop_khz){set_note("FULL VIEW");return;}
    neptun_khz::preserve_screen_markers(channel_,c,m);quick_apply(c,m,false);
}
__attribute__((noipa)) void M4LabView::flush_due(){
    if(settings_pending_&&chTimeNow()-settings_changed_>=MS2ST(1000)){
        settings_changed_=chTimeNow();flush_settings();
    }
}
void M4LabView::flush_settings(){
    if(!settings_pending_)return;
    if(save_settings())settings_pending_=false;
    else set_note("SETTINGS SAVE ERROR");
}
const neptun_config::Channel* M4LabView::view_bounds()const{
    return hold_?&captured_config_:!live_running_&&!captured_valid_&&saved_trace_.valid?&saved_trace_.config:nullptr;
}
F10E_UI_ATTR void M4LabView::quick_apply(const neptun_config::Channel& c,const neptun_a05::Markers& m,bool resume){
    if(state_==LabState::Error||record_open_)return;
    if(hold_){
        if(!neptun_config::same_acquisition(c,captured_config_)){set_note("START LIVE TO EDIT RF");return;}
        if(c.start_khz!=channel_.start_khz||c.stop_khz!=channel_.stop_khz){
            if(!captured_valid_){set_note("HOLD NO CACHE");return;}
            if(saved_trace_.valid&&archive_ready_&&archive_parser_ready_)project_reference(c,m,false);
            else project_hold(c,m);
            return;
        }
        copy_view(channel_,markers_,c,m);plot.set_quick_channel(c);plot.set_markers(m);mark_settings_dirty();plot.focus();return;
    }
    if((resume||live_running_||!saved_trace_.valid)&&!neptun_config::valid_live_request(c)){
        if(resume&&!live_running_)measure_live(false);
        set_note("MIN SPAN 10 kHz");plot.focus();return;
    }
    auto ref=reference_;
    ref.enabled=false;
    if(!neptun_a05::settings_valid(c,ref,m)){
        set_note("INVALID / REF RANGE");
        if(resume&&!live_running_)measure_live(false);
        plot.focus();return;
    }
    const bool changed=!neptun_a05::same_view_acquisition(channel_,c);
    if(saved_trace_.valid&&(c.start_khz!=channel_.start_khz||c.stop_khz!=channel_.stop_khz)){
        if(archive_ready_)project_reference(c,m,resume);else set_note("RESELECT CSV");return;
    }
    if(changed&&live_running_){disable_live_radio();state_=LabState::Stopped;}
    copy_view(channel_,markers_,c,m);reference_=ref;plot.set_markers(m);
    if(changed)invalidate_measurement(c);
    else plot.set_quick_channel(c);
    mark_settings_dirty();
    if(resume&&!live_running_)measure_live(false);
    refresh_reference();plot.focus();
}
// One exact entry for direct and keypad edits; common bounds and state.
__attribute__((noipa)) bool M4LabView::quick_edit(unsigned id,int d,unsigned col,bool numeric,bool resume){
    if(id==7){
        constexpr int scale=neptun_khz::keypad_scale;
        if(numeric&&(d<40*scale||d>80*scale||d%scale))return false;
        const unsigned n=unsigned(neptun_a05::bound_view(numeric?d/scale:int(plot.display_depth())+d,40,80));
        plot.set_depth(n);
        if(n!=40&&n!=60&&n!=80){plot.focus();return true;}
        // Existing discrete-depth persistence route, old file/wire schema.
        d=int(n)*scale;numeric=true;
    }
    auto c=channel_;auto m=markers_;
    const auto* bounds=numeric&&resume?nullptr:view_bounds();
    const unsigned lo=bounds?bounds->start_khz:0,hi=bounds?bounds->stop_khz:neptun_config::max_khz,mn=bounds?1u:neptun_config::min_live_span_khz;
    bool applied=false;
    if(numeric)applied=neptun_a05::edit_quick_number(c,m,id,d,lo,hi,mn)==neptun_a05::NumberResult::Ok;
    else if(col<neptun_khz::columns&&(id==17||id==18)){neptun_khz::set_screen_marker(c,m,id-17,col);applied=true;}
    else applied=neptun_a05::edit_quick_view(c,m,id,d,lo,hi,mn);
    if(applied)quick_apply(c,m,resume);
    return applied;
}
void M4LabView::sample(){
    if(storage_job_!=StorageJob::Idle){
        if(csv_direction_||setup_delta_||setup_select_||plot.take_delta()||plot.take_edit()||plot.take_column()<neptun_khz::columns)set_note("BUSY / CANCEL");
        csv_direction_=setup_delta_=0;setup_select_=false;plot.clear_quick();
        storage_step();return;
    }
    if(plot.keypad_active()){
        const unsigned action=plot.keypad_action();
        if(action){
            const int32_t hz=plot.keypad_hz();plot.keypad_end();
            if(setup_){visibility();if(action==1&&hz>=0)edit_setup(0,false,hz);else if(action==1)text_literal(setup_result,"INVALID NUMBER");if(setup_)setup_grid.focus();}
            else{
                visibility();
                if(action!=1||!quick_edit(plot.quick_id(),hz,255,true,resume_quick_)){
                    if(resume_quick_&&!live_running_)measure_live(false);
                    if(action==1)set_note("INVALID / EXACT GRID");plot.focus();
                }
                resume_quick_=false;
            }
        }
        return;
    }
    if(setup_){
        const int d=setup_delta_;const bool edit=setup_select_;setup_delta_=0;setup_select_=false;
        if(d)edit_setup(d,false);
        if(edit&&setup_&&!plot.keypad_active())edit_setup(0,true);
        if(!plot.keypad_active())flush_due();
        return;
    }
    if(!setup_){
        if(csv_direction_&&(!live_running_||(!pending_&&live_quiet_))){const int direction=csv_direction_;csv_direction_=0;browse_csv(direction);return;}
        if(archive_menu_)plot.clear_quick();
        else {
        const int d=plot.take_delta();const bool edit=plot.take_edit();const unsigned col=plot.take_column();
        if((d||edit||col<neptun_khz::columns)&&state_!=LabState::Error){
            if(csv_pending_.active()){cancel_csv();set_note("");}
            if(record_open_)set_note("STOP CSV FIRST");
            else if(edit){
                // Integer controls already have native encoder edits and
                // bounded increments; do not open a frequency-labelled or
                // alphanumeric keypad for nonfrequency values.
                const unsigned id=plot.quick_id();
                if(neptun_khz::quick_db(id)||id==19||id==24){set_note("ENC: ADJUST VALUE");return;}
                resume_quick_=live_running_;
                if(live_running_&&neptun_a05::range_field(id)){
                    stop_live(false);if(live_running_)return;
                }
                open_keypad(neptun_a05::quick_value(channel_,markers_,plot.quick_id()));return;
            }else{
                if(!quick_edit(plot.quick_id(),d,col,false,live_running_)&&saved_trace_.valid)refresh_reference();
            }
        }
        }
        if(!csv_direction_&&csv_auto_==2){accept_csv();return;}
        if(!live_running_)flush_due();
    }
    // Normal progress is completion-driven; this only recovers a lost wakeup.
    if(live_running_&&pending_)finish_live();
}
void initialize_app(NavigationView& nav){show_owned(nav,new M4LabView(nav));}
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
