// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_painter.hpp"
#include "theme.hpp"
#include "ui_navigation.hpp"
#include "ui_textentry.hpp"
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
#define NEPTUN_F187_PRALINE_GEOMETRY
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
#include "native_number.hpp"
#include "settings_codec.hpp"
#include "setup_controls.hpp"
#include "setup_cursor.hpp"
#include "plot_columns.hpp"
#include "stream_export.hpp"
#define NEPTUN_CSV_CLIENT
#include "csv_view.hpp"
#include "csv_wire.hpp"
#include "csv_service.hpp"
#undef NEPTUN_CSV_CLIENT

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
// Raw cache and record writes use one direct checked FatFs primitive.
static F10E_STORAGE_ATTR bool write_exact(FIL* file,const void* data,unsigned size){
    UINT written=0;
    return f_write(file,data,size,&written)==FR_OK&&written==size;
}
// Only formatted CSV uses the staging buffer.
struct FileSink {
    FIL* file;
    char* buffer;
    unsigned used{0};
    F10E_STORAGE_ATTR bool flush(){
        if(!used)return true;
        const bool ok=write_exact(file,buffer,used);used=0;return ok;
    }
    F10E_STORAGE_ATTR bool operator()(const char* data,unsigned size){
        if(size>512u)return flush()&&write_exact(file,data,size);
        if(size>512u-used&&!flush())return false;
        std::memcpy(buffer+used,data,size);used+=size;return true;
    }
};
// Bounded Hz-to-kHz rounding without a new 64-bit division import.
#if defined(NEPTUN_F187_FIELD_PAINTER)
// Shared physical field drawing; exact legacy QUICK/SET colours and positions.
// QUICK fills the entire 116x16 cell; SET only highlights its value rectangle.
static __attribute__((noipa)) void draw_field(Painter& p,const Font& font,int x,int y,
    int vx,unsigned vw,bool selected,bool quick,std::string_view title,std::string_view value){
    const Color bg=quick&&selected?Color::dark_cyan():Color::black();
    const Style label{font,bg,quick&&selected?Color::white():Color::cyan()};
    if(quick){
        p.fill_rectangle(Rect{x,y,116,16},bg);
        vx=x+int(title.size())*font.char_width();
    }
    p.draw_string(Point{x,y},label,title);
    if(!quick&&selected)p.fill_rectangle(Rect{vx,y,int(vw),16},Color::yellow());
    const Style val{font,!quick&&selected?Color::yellow():bg,!quick&&selected?Color::black():Color::yellow()};
    p.draw_string(Point{vx,y},val,value);
}
#endif
static uint32_t marker_khz(uint64_t hz){
    hz+=500u;
    if(hz>=4000000000ULL)return 4000000u+uint32_t(hz-4000000000ULL)/1000u;
    return uint32_t(hz)/1000u;
}
static F10E_UI_ATTR unsigned format_number(int64_t value,char* out){
#if defined(NEPTUN_F10F_DIRECT_FORMAT)
    return neptun_a05::format_native_number(value,out);
#else
    if(value<0||value>9999999999LL)return 0;
    neptun_export::Line l;l.s64(value);
    return neptun_a05::decimal_to_mhz(l.data,l.len,out);
#endif
}
class SpectrumPlot final:public Widget {
public:
    __attribute__((noipa)) SpectrumPlot(){set_parent_rect({4,0,232,276});set_focusable(true);}
    __attribute__((noipa)) void set_channel(const neptun_config::Channel& c){channel_=c;view_rate_=0;if(ref_trace_&&!ref_trace_->view_matches(c))reference_trace(nullptr);clear();}
    __attribute__((noipa)) void reference_trace(const neptun_a05::SavedTrace* p,unsigned n=0){if(!p&&!ref_trace_)return;ref_trace_=p;ref_number_=n;peak_state_=0;reference_dirty_=true;set_dirty();}
    bool has_reference()const{return ref_trace_!=nullptr;}
    bool restore_hold(const neptun_a05::SavedTrace& saved,const neptun_config::Channel& view){
        if(!saved.valid||!trace_.configure(saved.grid,render_.columns,live_width))return false;
        channel_=view;view_rate_=saved.rate;
        for(unsigned i=0;i<live_width;++i){if(saved.level[i]!=255){render_.columns[i].key=saved.key[i];render_.columns[i].generation=1;render_.columns[i].level=saved.level[i];render_.columns[i].valid=true;}}
        live_changed();return true;
    }
    static constexpr unsigned live_width=205; // 232px module, 26px axis, 1px border
    neptun_module::Trace& trace(){return trace_;}
    bool configure_trace(const neptun_module::Grid& g){
        live_changed();return trace_.configure(g,render_.columns,live_width)&&trace_.begin_pass();
    }
    __attribute__((noipa)) void live_changed(){primary_trace_=true;spectrum_dirty_=true;peak_state_=0;set_dirty();}
    __attribute__((noipa)) bool spectrum_peak(neptun_module::Peak& p,bool archive=false){
        if(!peak_state_)peak_state_=(archive?neptun_a05::saved_peak(*ref_trace_,cached_peak_):trace_.peak(cached_peak_))?2u:1u;
        if(peak_state_!=2)return false;
        p=cached_peak_;return true;
    }
    bool splash_active()const{return splash_;}
    void focus_splash(){if(!has_focus())focus();}
    __attribute__((noipa)) void dismiss_splash(){splash_=false;clear_quick();invalidate();}
    void set_identity(const char* data){
        if(!data[0]||!data[29]||data[28]||data[57])return;
        for(unsigned i=0;i<58;++i)if(data[i]&&(uint8_t(data[i])<32u||uint8_t(data[i])>126u))return;
        std::memcpy(render_.text_cache,data,58);
    }
    void on_show() override {render_valid_=false;}
    void on_focus() override {set_dirty();}
    void on_blur() override {set_dirty();}
    __attribute__((noipa)) void invalidate(){render_valid_=false;set_dirty();}
    F10E_UI_ATTR void message(unsigned slot,std::string_view v){
        // Routine status is not a permanent screen row. Actual faults, CSV
        // progress and calibrated reference values remain visible.
        char* p=render_.messages[slot];const unsigned n=v.size()>29?29:unsigned(v.size());
        bool changed=p[n]!=0;for(unsigned i=0;i<n;++i)if(p[i]!=v[i])changed=true;
        if(!changed)return;
        for(unsigned i=0;i<n;++i)p[i]=v[i];
        p[n]=0;set_dirty();
    }
    void keypad_begin(){keypad_=true;keypad_action_=0;keypad_value_=-1;}
    void keypad_result(unsigned action,int64_t value){keypad_action_=action;keypad_value_=value;}
    void keypad_end(){keypad_=false;keypad_action_=0;invalidate();}
    bool keypad_active() const{return keypad_;}
    unsigned keypad_action() const{return keypad_action_;}
    int64_t keypad_hz() const{return keypad_value_;}
    unsigned quick_id() const{return neptun_a05::visible_quick_field(quick_index_,markers_);}
    int take_delta(){const int d=quick_delta_;quick_delta_=0;return d;}
    bool take_edit(){const bool v=quick_edit_;quick_edit_=false;return v;}
    __attribute__((noipa)) void clear_quick(){quick_delta_=0;quick_edit_=false;}
    F10E_UI_ATTR void set_quick_channel(const neptun_config::Channel& c){channel_=c;set_dirty();}
    bool on_touch(const TouchEvent e) override {
        if(splash_){if(e.type==TouchEvent::Type::End)dismiss_splash();return true;}
        if(keypad_)return false;
        {
            const auto r=screen_rect();
            const int x=e.point.x()-r.left(),y=e.point.y()-r.top();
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
    }
    bool on_key(const KeyEvent e) override {
        if(splash_){dismiss_splash();return true;}
        if(keypad_)return false;
        {
            if(e==KeyEvent::Select){quick_edit_=true;return true;}
            if(e==KeyEvent::Left||e==KeyEvent::Right){
                clear_quick();quick_index_=(quick_index_+(e==KeyEvent::Left?11u:1u))%12u;
                set_dirty();return true;
            }
            return false;
        }
    }
    bool on_encoder(const EncoderEvent e) override {
        if(splash_){dismiss_splash();return true;}
        if(keypad_)return false;
        const int d=e>32?32:e< -32?-32:int(e);
        quick_delta_+=d;
        if(quick_delta_>32)quick_delta_=32;else if(quick_delta_< -32)quick_delta_=-32;
        return true;
    }
    F10E_UI_ATTR void set_markers(const neptun_a05::Markers& v){if(markers_.mode!=v.mode)render_valid_=false;markers_=v;set_dirty();}
    F10E_UI_ATTR void clear(){
        trace_.freeze();
        for(auto& c:render_.columns)c.valid=false;
        live_changed();primary_trace_=false;
    }
    struct HeaderPaint {Painter& painter;int x;bool full;};
    F10E_UI_ATTR void cached_line(const HeaderPaint& hp,unsigned slot,int y,std::string_view value,bool green=false){
        const Style st{style().font,Color::black(),green?Color::green():Color::yellow()};
        auto& p=hp.painter;const int x=hp.x;const bool full=hp.full;
        const unsigned fw=st.font.char_width();
        unsigned n=231u/fw;if(n>29)n=29;
        const unsigned bit=1u<<slot;
        char* line=render_.text_cache[slot];
        if(!neptun_a05::cache_line(line,n,value.data(),unsigned(value.size()),full||green!=bool(text_green_&bit)))return;
        if(green)text_green_|=bit;else text_green_&=~bit;
        p.draw_string(Point{x,y},st,std::string_view{line,n});
        if(slot==6){
            const Style unit{st.font,st.background,Color::cyan()};
            for(unsigned i=2;i<n;++i){
                const char c=line[i];
                if(c=='G'||c=='M'||c=='k'||c=='H'||c=='z'||c=='d'||c=='B')p.draw_string(Point{x+int(i*fw),y},unit,std::string_view{line+i,1});
            }
        }
    }
    F10E_UI_ATTR void quick_text(Painter& p,int x,int y,unsigned ordinal,bool full){
        const unsigned id=neptun_a05::visible_quick_field(ordinal,markers_);
        const int64_t hz=neptun_a05::quick_value(channel_,markers_,id);
        const unsigned mask=1u<<ordinal;
        const bool selected=ordinal==quick_index_&&has_focus();
        if(!full&&render_.quick_cache[ordinal]==hz&&selected==bool(quick_selected_&mask))return;
        render_.quick_cache[ordinal]=hz;
        if(selected)quick_selected_|=mask;else quick_selected_&=~mask;
        const char* name=neptun_a05::quick_label(ordinal);
#if defined(NEPTUN_F187_FIELD_PAINTER)
        char digits[11];const unsigned n=format_number(hz,digits);
        draw_field(p,style().font,x,y,0,0,selected,true,local_view(name),std::string_view{digits,n});
#else
        const Color bg=selected?Color::dark_cyan():Color::black();
        const auto& font=style().font;
        const Style label{font,bg,selected?Color::white():Color::cyan()};
        const Style value{font,bg,Color::yellow()};
        p.fill_rectangle(Rect{x,y,116,16},bg);
        const auto title=local_view(name);p.draw_string(Point{x,y},label,title);
        const int end=x+int(title.size())*font.char_width();
        char digits[11];const unsigned n=format_number(hz,digits);
        p.draw_string(Point{end,y},value,std::string_view{digits,n});
#endif
    }
#if defined(NEPTUN_F10F_GRAPH_CONTEXT)
    struct GraphPaint {int x,top,h;unsigned depth,ap,m1,m2,horizontal,horizontal2,peak_col,peak_top;bool full;};
    __attribute__((noipa)) void draw_graph(const GraphPaint& g){
        const int x=g.x,top=g.top,h=g.h;
        const unsigned depth=g.depth,ap=g.ap,m1=g.m1,m2=g.m2,horizontal=g.horizontal,horizontal2=g.horizontal2;
        const unsigned peak_col=g.peak_col,peak_top=g.peak_top;
        const bool full=g.full;
        static const Color ink[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.plot_ink")))={Color::black(),Color::grey(),Color::white(),Color::cyan(),Color::yellow(),
            Color::green(),Color::magenta(),Color::dark_orange(),Color::white()};
        for(unsigned col=0;col<live_width;++col){
            const unsigned vertical=col==m2?2u:col==m1?1u:col==ap?3u:0u;
            const unsigned prior_vertical=col==last_m2_?2u:col==last_m1_?1u:col==last_ap_?3u:0u;
            const unsigned tick=col==peak_col?peak_top:neptun_a05::no_row;
            const unsigned prior_tick=col==last_peak_col_?last_peak_top_:neptun_a05::no_row;
            const auto dirty=neptun_a05::dirty_rows(render_.old_runs[col],render_.next_runs[col],unsigned(h),full||last_horizontal2_!=horizontal2,
                prior_vertical,vertical,last_horizontal_,horizontal,prior_tick,tick);
            if(dirty.lo==neptun_a05::no_row)continue;
            neptun_a05::paint_column(render_.column_buf,ink,dirty,render_.next_runs[col],ref_trace_?&render_.ref_runs[col]:nullptr,
                unsigned(h),col==51||col==102||col==153,vertical,horizontal,horizontal2,tick,false,(col&1u)!=0);
            const unsigned count=unsigned(dirty.hi)-dirty.lo+1u;
            portapack::display.start_pixels(Rect{x+int(col),top+int(dirty.lo),1,int(count)});
            portapack::display.stream_pixels(render_.column_buf+dirty.lo,count);
            render_.old_runs[col]=render_.next_runs[col];
        }
        last_ap_=ap;last_horizontal2_=horizontal2;last_m1_=m1;last_m2_=m2;last_peak_col_=peak_col;last_peak_top_=peak_top;last_horizontal_=horizontal;
        last_top_=top;last_x_=x;last_h_=h;last_depth_=depth;render_valid_=true;
    }
#endif
    __attribute__((noipa)) void paint_details(const HeaderPaint& hp,int oy,bool have_first,bool have_second,const neptun_module::Peak& first,const neptun_module::Peak& second){
        unsigned detail_y=oy+64;
        for(unsigned row=0;row<2;++row){
            const unsigned mask=row?24u:6u;
            if((markers_.mode&mask)!=mask)continue;
            neptun_export::Line l;
            if(!row){
                neptun_core::Delta delta{};
                if(have_first&&have_second&&neptun_core::delta_marker(first,second,delta)){
                    const bool neg=delta.frequency<0;
                    const uint64_t mag=uint64_t(neg?-delta.frequency:delta.frequency);
                    l.str("D ");neptun_a05::grouped_delta(l,neg?-int64_t((mag+1024u)>>11u):int64_t((mag+1024u)>>11u));l.ch(' ');
                    l.s64(delta.level_db);l.str("dB");
                    if(!delta.same_generation)l.ch('*');
                    if(!first.sample.level||first.sample.level==80||!second.sample.level||second.sample.level==80)l.ch('~');
                }else l.str("DELTA NO DATA");
            }else{
                l.str("H1 ");l.s64(markers_.level);l.str(" H2 ");l.s64(markers_.level2);l.str(" D ");l.s64(int(markers_.level2)-markers_.level);l.str("dB");
            }
            cached_line(hp,6+row,detail_y,std::string_view{l.data,l.len});
            detail_y+=16;
        }
    }
    struct MarkerPaint {uint8_t ap,m1,m2,peak_col,peak_top;};
#if defined(NEPTUN_F18_MARKER_INLINE)
    __attribute__((always_inline)) inline
#else
    __attribute__((noipa))
#endif
    MarkerPaint paint_markers(const HeaderPaint& hp,int oy,unsigned depth,unsigned h,uint32_t step,bool rx_fault){
        neptun_module::Peak peaks[3]{};
        const auto& first=peaks[1];const auto& second=peaks[2];
        const int64_t lo=neptun_mk::khz_hz(channel_.start_khz),hi=neptun_mk::khz_hz(channel_.stop_khz);
        const unsigned mode=markers_.mode;
        const bool archive=!primary_trace_&&ref_trace_&&ref_trace_->valid;
        const bool have_ap=(mode&1)&&spectrum_peak(peaks[0],archive);
        const void* source=archive?static_cast<const void*>(ref_trace_):static_cast<const void*>(&trace_);
        const auto read=archive?neptun_a05::read_saved_column:neptun_a05::read_live_column;
        const auto marker_step=archive?ref_trace_->grid.step():step;
        unsigned marker_cols[2],have=0;
        for(unsigned i=0;i<2;++i){
            const int64_t hz=i?markers_.b_hz:markers_.a_hz;
            marker_cols[i]=neptun_a05::no_row;
            if(mode&(2u<<i)){
                marker_cols[i]=neptun_a05::marker_column(lo,hi,hz);
                if(neptun_a05::marker_sample_read(source,read,marker_cols[i],hz*neptun_module::units,marker_step,peaks[i+1]))have|=1u<<i;
            }
        }
        const bool have_first=have&1u,have_second=have&2u;
        const bool found=have_ap||have;
        const auto& peak=peaks[have_ap?0u:have_first?1u:have_second?2u:0u];
        char pk[]="PK 0000.000M -00dBFS";
        const char* headline="NO MARKER DATA";
        if(rx_fault||(render_.messages[0][0]&&render_.messages[1][0]))headline=render_.messages[0];
        else if(found){
            neptun_measure::format_full_peak(marker_khz((uint64_t(peak.sample.frequency)+1024u)>>11u),peak.sample.level,pk);
            if(have_ap){pk[0]='A';pk[1]='P';}else{pk[0]='M';pk[1]=have_first?'1':'2';}
            if(!archive&&!view_rate_&&neptun_config::wide(channel_)&&!trace_.complete())pk[2]='*';
            headline=pk;
        }
        cached_line(hp,5,oy+32,local_view(headline));

        paint_details(hp,oy,have_first,have_second,first,second);
        const unsigned ap=have_ap?unsigned(peak.column):neptun_a05::no_row;
        const unsigned m1=(mode&2)?marker_cols[0]:neptun_a05::no_row;
        const unsigned m2=(mode&4)?marker_cols[1]:neptun_a05::no_row;
        const unsigned peak_col=found?unsigned(peak.column):neptun_a05::no_row;
        const unsigned py=found?neptun_a05::plot_y(peak.sample.level,depth,unsigned(h)):0;
        const unsigned peak_top=py>6?py-6:0;
        return {uint8_t(ap),uint8_t(m1),uint8_t(m2),uint8_t(peak_col),uint8_t(peak_top)};
    }
    F10E_UI_ATTR void paint_splash(Painter& p,const Rect& r){
        p.fill_rectangle(r,Color::black());
        const int x=r.left(),y=r.top();
        static constexpr char labels[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.splash_labels")))=
            "NEPTUN\0n-SPECTR\0RF SPECTRUM ANALYZER\0F18 / HackRF Pro\0LIVE / HOLD / ARCHIVE\0DEVELOPED BY\0AUTHOR.BIN not set\0\0UKRAINE 2026\0PRESS ANY KEY / TOUCH";
        static constexpr uint8_t positions[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.splash_positions")))=
            {92,6,84,22,36,38,52,48,36,60,68,78,4,88,4,98,68,122,32,139};
        const char* label=labels;
        for(unsigned i=0;i<10;++i){
            const char* text=label;
            if(i==6&&render_.text_cache[0][0])text=render_.text_cache[0];
            if(i==7)text=render_.text_cache[1];
            const Style st{style().font,Color::black(),(0x289u&(1u<<i))?Color::cyan():Color::white()};
            draw_literal(p,Point{x+positions[2*i],y+2*positions[2*i+1]},st,text);
            label+=std::strlen(label)+1;
        }
        p.fill_rectangle(Rect{x+12,y+144,208,1},Color::cyan());
        p.fill_rectangle(Rect{x+100,y+220,32,8},Color::blue());
        p.fill_rectangle(Rect{x+100,y+228,32,8},Color::yellow());
    }
    void paint_live(Painter& p,const Rect& r){
        if(splash_){paint_splash(p,r);return;}
        const int ox=r.left(),oy=r.top();
        const bool rx_fault=neptun_a05::rx_fault_message(render_.messages[0]);
        const unsigned diagnostics=1u+neptun_a05::plot_message_rows(render_.messages[0],render_.messages[1]);
        const unsigned delta_rows=((markers_.mode&6)==6)+((markers_.mode&24)==24);
        const int x=ox+26,top=oy+50+int(delta_rows+diagnostics)*16,h=r.height()-(top-oy)-66;
        if(r.width()!=232||h<16||h>int(neptun_a05::plot_max_height))return;
        const unsigned depth=channel_.depth;
        const bool layout_changed=!render_valid_||last_top_!=top||last_x_!=x||last_h_!=h;
        const bool full=layout_changed||last_depth_!=depth||(parent()&&parent()->dirty());
        if(layout_changed)p.fill_rectangle(r,Color::black());
        const Style grey{style().font,Color::black(),Color::grey()};
        const HeaderPaint hp{p,ox+1,full};
        for(unsigned i=0;i<12;++i)quick_text(p,ox+int(i%2)*116,oy+int(i/2)*16+(i>=4?180:0),i,full);
        const uint32_t rate=view_rate_?view_rate_:neptun_config::sample_rate(channel_);
        const uint32_t step=rate<<(3-channel_.fft_shift);

        if(full){
        p.draw_rectangle(Rect{x-1,top-1,207,h+2},Color::grey());
        for(unsigned j=0;j<=4;++j){
            const unsigned db=j*depth/4u;
            char tick[4];tick[0]=j?'-':' ';tick[1]=char('0'+db/10u);tick[2]=char('0'+db%10u);tick[3]=0;
            const int gy=top+int(j*unsigned(h-1)/4u);
            int ty=gy-7;if(ty<top)ty=top;if(ty>top+h-16)ty=top+h-16;
            draw_literal(p,Point{ox,ty},grey,tick);
        }}
        const unsigned horizontal=(markers_.mode&8)?neptun_a05::plot_y(unsigned(80+markers_.level),depth,unsigned(h)):neptun_a05::no_row;
        const unsigned horizontal2=(markers_.mode&16)?neptun_a05::plot_y(unsigned(80+markers_.level2),depth,unsigned(h)):neptun_a05::no_row;
        const char* status=render_.messages[1][0]?render_.messages[1]:render_.messages[0][0]&&!rx_fault?render_.messages[0]:nullptr;
        char ref_label[]="REF F7_0000.csv RF DIFF";
        if(ref_trace_){neptun_mk::fixed_decimal(ref_label+7,4,ref_number_);if(ref_trace_->native){ref_label[12]='n';ref_label[13]='s';ref_label[14]='p';}if(ref_trace_->same_rf(channel_,rate))ref_label[15]=0;}
        cached_line(hp,4,oy+48,local_view(status?status:ref_trace_?ref_label:render_.messages[2][0]?render_.messages[2]:"SWT -- RATE --"),!rx_fault&&!status);
        const auto marker=paint_markers(hp,oy,depth,unsigned(h),step,rx_fault);
        const unsigned ap=marker.ap,m1=marker.m1,m2=marker.m2;
        const bool dense=neptun_mk::dense_span(channel_.stop_khz-channel_.start_khz,rate,channel_.fft_shift);
        if(full||spectrum_dirty_){neptun_a05::raster_columns(&trace_,render_.next_runs,depth,unsigned(h),step,dense);spectrum_dirty_=false;}
        const bool redraw_graph=full||reference_dirty_;
        if(redraw_graph&&ref_trace_)neptun_a05::saved_runs(*ref_trace_,render_.ref_runs,depth,unsigned(h));
        reference_dirty_=false;
        const unsigned peak_col=marker.peak_col,peak_top=marker.peak_top;
#if defined(NEPTUN_F10F_GRAPH_CONTEXT)
        const GraphPaint g{x,top,h,depth,ap,m1,m2,horizontal,horizontal2,peak_col,peak_top,redraw_graph};
        draw_graph(g);
#else
        static const Color ink[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.plot_ink")))={Color::black(),Color::grey(),Color::white(),Color::cyan(),Color::yellow(),
            Color::green(),Color::magenta(),Color::dark_orange(),Color::white()};
        for(unsigned col=0;col<live_width;++col){
            const unsigned vertical=col==m2?2u:col==m1?1u:col==ap?3u:0u;
            const unsigned prior_vertical=col==last_m2_?2u:col==last_m1_?1u:col==last_ap_?3u:0u;
            const unsigned tick=col==peak_col?peak_top:neptun_a05::no_row;
            const unsigned prior_tick=col==last_peak_col_?last_peak_top_:neptun_a05::no_row;
            const auto dirty=neptun_a05::dirty_rows(render_.old_runs[col],render_.next_runs[col],unsigned(h),redraw_graph||last_horizontal2_!=horizontal2,
                prior_vertical,vertical,last_horizontal_,horizontal,prior_tick,tick);
            if(dirty.lo==neptun_a05::no_row)continue;
            neptun_a05::paint_column(render_.column_buf,ink,dirty,render_.next_runs[col],ref_trace_?&render_.ref_runs[col]:nullptr,
                unsigned(h),col==51||col==102||col==153,vertical,horizontal,horizontal2,tick,false,(col&1u)!=0);
            const unsigned count=unsigned(dirty.hi)-dirty.lo+1u;
            portapack::display.start_pixels(Rect{x+int(col),top+int(dirty.lo),1,int(count)});
            portapack::display.stream_pixels(render_.column_buf+dirty.lo,count);
            render_.old_runs[col]=render_.next_runs[col];
        }
        last_ap_=ap;last_horizontal2_=horizontal2;last_m1_=m1;last_m2_=m2;last_peak_col_=peak_col;last_peak_top_=peak_top;last_horizontal_=horizontal;
        last_top_=top;last_x_=x;last_h_=h;last_depth_=depth;render_valid_=true;
#endif
    }
    uint32_t take_paint_ticks(){const auto v=paint_ticks_;paint_ticks_=0;return v;}
    void paint(Painter& p) override {const auto start=chTimeNow();paint_live(p,screen_rect());paint_ticks_+=chTimeNow()-start;}
private:
    neptun_config::Channel channel_{};
    neptun_module::Trace trace_{};
    neptun_a05::Markers markers_{};
    int64_t keypad_value_{-1};unsigned keypad_action_{0};
    unsigned quick_index_{0},quick_touch_{12};
    int quick_delta_{0};bool keypad_{false},quick_edit_{false},quick_armed_{false};
    uint32_t view_rate_{0};
    const neptun_a05::SavedTrace* ref_trace_{nullptr};
    unsigned ref_number_{0};
    // Group value-initialized rendering buffers. No changed array extent,
    // lifetime, initial value or visibility; one aggregate owner.
    struct RenderBuffers {
        neptun_a05::ColumnRun ref_runs[live_width];
        neptun_module::StoredColumn columns[live_width];
        neptun_a05::ColumnRun old_runs[live_width],next_runs[live_width];
        Color column_buf[neptun_a05::plot_max_height];
        int64_t quick_cache[12];
        char messages[3][30],text_cache[8][29];
    } render_{};
    neptun_module::Peak cached_peak_{};
    uint8_t peak_state_{0};bool spectrum_dirty_{true},reference_dirty_{false},primary_trace_{false},splash_{true};
    unsigned quick_selected_{0},text_green_{0};
    unsigned last_ap_{255},last_horizontal2_{255},last_m1_{255},last_m2_{255},last_peak_col_{255},last_peak_top_{255},last_horizontal_{255},last_depth_{0};
    int last_top_{0},last_x_{0},last_h_{0};bool render_valid_{false};
    uint32_t paint_ticks_{0};
};
// Single button implementation; only CSV handles encoder events.
class CompactButton final:public Button {
public:
    __attribute__((noipa)) CompactButton(Rect r,const char* title,int* direction=nullptr):Button{r,title,false},direction_{direction}{}
    __attribute__((noipa)) ~CompactButton() override {}
    bool on_encoder(const EncoderEvent e) override {
        if(!direction_)return false;
        if(e)*direction_=e>0?1:-1;
        return true;
    }
private:
    int* direction_;
};
class M4LabView;
class SetupGrid final:public Widget {
public:
    __attribute__((noipa)) explicit SetupGrid(M4LabView& owner):Widget{Rect{4,0,232,256}},owner_{owner}{set_focusable(true);}
    void reset();
    void paint(Painter& p) override;
    void on_focus() override {set_dirty();}
    void on_blur() override {set_dirty();}
    void on_show() override {set_dirty();}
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
    ~M4LabView() override {shutdown_owned();if(settings_pending_)save_settings();}
    std::string title() const override {return "n-SPECTR";}
    void focus() override {if(setup_)setup_grid.focus();else start_button.focus();}
private:
    friend class SetupGrid;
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
    void finish_live();
    void continue_capture();
    void captured_early();
    bool pretuned_{false};uint32_t pretuned_at_{0};
    bool retire_capture(bool wait);
    bool pending_{false};uint32_t requested_at_{0};
    neptun_config::SweepStats speed_{};
    neptun_config_wire::Profile profile_{};uint32_t tune_ticks_{};
    void show_speed();
    void disable_live_radio();
    void live_fault(const char* hint="NEPTUN RX OWNERSHIP");
    void ensure_image();
    neptun_rx_result::Status read_live_result() const;
    bool valid_live_request() const;
    void clear_live_grant();
    uint32_t live_fs()const{return neptun_config::sample_rate(channel_);}
    neptun_config::Channel channel_{},captured_config_{};
    neptun_spectrum::Frame captured_{};
    neptun_module::Grid grid_{};
    neptun_module::TileIndex tile_index_{0};
    bool tile_ready_{false},settling_{false};
    enum class StorageJob:uint8_t { Idle, Wide, Narrow, ReadCompare, ProjectHold, ProjectRef };
    StorageJob storage_job_{StorageJob::Idle};
    unsigned export_index_{0};
    neptun_export::ExportLease export_lease_{};uint32_t export_token_{};
    // One value-initialized owner for all storage and capture work buffers.
    // No buffer sharing between simultaneous operations, same extents.
    struct StorageBuffers {
        FIL record_file,cache_input;
        neptun_export::CacheTile export_tile;
        neptun_a05::ArchiveBlock archive_block;
        uint8_t captured_bins[2048];
        union Scratch {
            char output[512];
            neptun_a05::SavedTrace incoming;
            Scratch():output{}{}
        } scratch;
        static_assert(std::is_trivially_destructible<neptun_a05::SavedTrace>::value,"CSV scratch lifetime");
    } buffers_{};
    bool open_hold_raw();
    bool read_raw_header(neptun_export::CacheHeader& header);
    bool read_hold_tile(unsigned n,neptun_a05::SavedTrace* incoming=nullptr,uint8_t* scratch=nullptr);
    bool seek_native_range();
    void hold_error(const char* note);
    bool export_cache();
    bool acquire_export(unsigned n,uint32_t seq,uint32_t tick,uint32_t tile);
    enum class StorageStep:uint8_t { Continue, Complete, Error };
    void release_export();
    StorageStep storage_slice(StorageJob job,unsigned export_count);
    void storage_step();
    void finish_storage(bool ok);
    bool record_open_{false};
    neptun_export::StreamCapture recording_{};
    bool close_record();
    bool prepare_grid(bool retain=false);
    bool prepare_tile();
    void sync_run_button();
    bool tune_checked(int64_t center);
    neptun_cal::Reference reference_{};
    neptun_cal::Diagnostic captured_diag_{};
    uint32_t applied_rate_{0};
    bool captured_valid_{false},setup_{false};
    unsigned file_no_{0},csv_file_no_{0};
    uint16_t csv_open_no_{0},csv_loaded_no_{0};
    int csv_direction_{0};
    neptun_a05::CsvDeferred csv_pending_{};
    bool hold_{false},hold_capture_{false},resume_after_storage_{false};
    unsigned hold_raw_no_{neptun_a05::csv_none},project_end_{0};
    uint32_t project_seq_{0};
    neptun_config::Channel target_view_{};
    neptun_a05::Markers target_markers_{};
    neptun_a05::SavedTrace saved_trace_{},staged_ref_{};
    unsigned archive_no_{neptun_a05::csv_none},archive_rows_{0},archive_pos_{0},archive_end_{0};
    neptun_a05::ArchiveRows archive_layout_{};
#if defined(NEPTUN_F187_DIRECT_NSP)
    neptun_export::NativeIndex native_index_{};
    FATFS* native_fs_{};DWORD native_cluster_{};WORD native_mount_{};
    bool native_direct_{false};
    bool check_native_tile(unsigned n,uint32_t digest);
#else
    static constexpr bool native_direct_=false;
#endif
    bool archive_write_{false},archive_read_{false},archive_ready_{false},native_read_{false},splash_pending_{true};
    void archive_open_error(const char* why,bool opened);
    bool retire_for_archive(bool resume);
    neptun_a05::SavedTrace& begin_incoming(const neptun_config::Channel& c);
    bool begin_archive_job(StorageJob job,const neptun_config::Channel& c,neptun_csv_wire::Packet& packet);
    bool make_archive(unsigned n);
    void discard_archive();
    bool cache_rows(const uint8_t* data,unsigned n,bool last=false);
    void project_reference(const neptun_config::Channel& c,const neptun_a05::Markers& m,bool resume);
    void project_hold(const neptun_config::Channel& c,const neptun_a05::Markers& m);
    bool publish_hold();
    void stage_view(const neptun_config::Channel& c,const neptun_a05::Markers& m);
    void adopt_target_view();
    void attach_saved_reference();
    void mark_settings_dirty();
    void refresh_reference();
    void open_csv(unsigned n);
    void browse_csv(int direction);
    void csv_file_note(bool saved);
    bool csv_rpc(neptun_csv_wire::Packet& packet,unsigned op,const uint8_t* data=nullptr,unsigned length=0);
    neptun_a05::SetupCursor setup_cursor_{};
    int setup_delta_{0};bool setup_select_{false};
    void setup_queue(int d);
    void setup_open();
    void setup_refresh();
    void setup_return();
    void invalidate_measurement(const neptun_config::Channel& c);
    void start_storage(const char* status);
    void setup_close();
    void edit_setup(int d,bool select,int64_t number=-1);
    neptun_a05::Markers markers_{};
    void save_measurement();
    F10E_UI_ATTR void csv_status(const char* s){if(setup_)text_literal(setup_result,s);else set_note(s);}
    SetupGrid setup_grid{*this};
    Text setup_result{{4,272,232,16}};
    CompactButton setup_save{{122,278,55,26},"CSV",&csv_direction_};
    CompactButton setup_button{{63,278,55,26},"SET"};
    const char* live_block_reason() const;
    void measure_live(bool focus_run=true,bool retain=false);
    void stop_live(bool focus_run=true);
    SpectrumPlot plot{};
    Text frame_line{{4,256,232,16},"NO FRAME"};
    void visibility();
    F10E_UI_ATTR void message(bool note,const char* v){plot.message(note,local_view(v));}
    void set_status(const char* v){message(false,v);}
    void set_note(const char* v){message(true,v);}
    F10E_UI_ATTR void set_messages(const char* status,const char* note){set_status(status);set_note(note);}
    __attribute__((noipa)) void stop_error(const char* status){disable_live_radio();state_=LabState::Stopped;set_status(status);}
    bool channel_empty() const;
    void show_frame(uint32_t fft_ticks);
    void start();
    void stop();
    void sample();
    void shutdown_owned();
    CompactButton start_button{{4,278,55,26},"START"};
    unsigned run_label_{0};
    CompactButton exit_button{{181,278,55,26},"EXIT"};
    MessageHandlerRegistration frame_handler{Message::ID::DisplayFrameSync,[this](const Message* const){sample();}};
    MessageHandlerRegistration capture_handler{Message::ID::SpecAnCaptured,[this](const Message* const p){
        const auto& v=*static_cast<const SpecAnCapturedMessage*>(p);
        if(!pending_||v.seq!=live_request_)return;
        if(v.gen==neptun_config_wire::captured_generation)captured_early();
        else if(v.gen==neptun_config_wire::bulk_generation)finish_live();
    }};
    NavigationView& nav_;
    std::string number_text_{};
    void open_keypad(int64_t value);
    void sample_keypad();
    bool settings_pending_{false},resume_quick_{false};
    uint32_t settings_changed_{0};
    void quick_apply(const neptun_config::Channel& c,const neptun_a05::Markers& m,bool resume);
    void flush_settings();
    void flush_due();
    void bind_button(Button& b);
    void button_selected(Button& b);
    neptun_a05::SettingsRecord saved_settings_{};
    unsigned settings_slot_{1};
    bool storage_idle()const;
    void load_settings();
    bool save_settings();
};
M4LabView::M4LabView(NavigationView& nav):nav_{nav}{
    add_children({&frame_line,&plot,&start_button,&exit_button,
                  &setup_result,&setup_save,&setup_button,&setup_grid});
    bind_button(setup_button);
    bind_button(setup_save);
    bind_button(start_button);
    bind_button(exit_button);
    load_settings();
    neptun_a05::keep_markers_visible(channel_,markers_);
    plot.set_channel(channel_);plot.set_markers(markers_);
    if(const auto* why=live_block_reason())set_status(why);
    plot.set_parent_rect({4,0,232,304});visibility();
}
__attribute__((noipa,flatten)) void M4LabView::bind_button(Button& b){
    b.on_select=[this](Button& button){button_selected(button);};
}
__attribute__((noipa)) void M4LabView::button_selected(Button& b){
    if(splash_pending_)return;
    if(storage_job_!=StorageJob::Idle){if(&b==&start_button)finish_storage(false);return;}
    if(csv_pending_.active()){csv_pending_.cancel();csv_direction_=0;set_note("");}
    if(&b==&setup_button){if(!setup_)setup_open();}
    else if(&b==&exit_button){if(setup_)setup_close();else if(state_!=LabState::Error)nav_.pop();}
    else if(&b==&setup_save){
        if(setup_)return;
        if(record_open_){set_note("CSV BUSY");return;}
        csv_direction_=0;resume_after_storage_=live_running_;
        if(live_running_)stop_live();
        save_measurement();
        if(!live_running_&&storage_job_==StorageJob::Idle)resume_after_storage_=false;
        start_button.focus();
    }
    else if(&b==&start_button&&!setup_){if(live_running_)stop();else start();}
}
__attribute__((noipa)) void M4LabView::visibility(){
    const bool keypad=plot.keypad_active();
    plot.invalidate();
    const bool show_setup=setup_&&!keypad;
    frame_line.hidden(!show_setup);
    plot.hidden(show_setup||keypad);
    sync_run_button();start_button.hidden(setup_||keypad||splash_pending_);
    exit_button.set_parent_rect(show_setup?Rect{4,288,232,16}:Rect{181,278,55,26});
    exit_button.set_text(show_setup?"BACK":"EXIT");
    exit_button.hidden(keypad||splash_pending_);
    setup_button.hidden(setup_||keypad||splash_pending_);
    setup_save.hidden(setup_||keypad||splash_pending_);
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
static F10E_STORAGE_ATTR bool read_exact_close(FIL& file,void* data,UINT length){
    const bool ok=read_exact(file,data,length);
    const auto closed=f_close(&file);
    return ok&&closed==FR_OK;
}
static F10E_STORAGE_ATTR unsigned read_record(FIL& file,const char16_t* path,void* data,UINT size){
    const auto opened=f_open(&file,reinterpret_cast<const TCHAR*>(path),FA_READ);
    if(opened!=FR_OK)return opened==FR_NO_FILE||opened==FR_NO_PATH?0:2;
    if(f_size(&file)!=size){f_close(&file);return 2;}
    return read_exact_close(file,data,size)?1:2;
}
static F10E_STORAGE_ATTR unsigned read_slot(FIL& file,unsigned slot,unsigned kind,void* data,UINT size){
    char16_t path[21];neptun_a05::make_record_path(path,slot,kind);
    return read_record(file,path,data,size);
}
static __attribute__((noipa)) bool ensure_dir(const char16_t* path){
    const auto rc=f_mkdir(reinterpret_cast<const TCHAR*>(path));
    return rc==FR_OK||rc==FR_EXIST;
}
static F10E_STORAGE_ATTR bool write_record(unsigned slot,unsigned kind,const void* data,UINT size,void* check){
    char16_t path[21];neptun_a05::make_record_path(path,slot,kind);
    if(!ensure_dir(u"/NEPTUN"))return false;
    FIL file{};if(f_open(&file,reinterpret_cast<const TCHAR*>(path),FA_WRITE|FA_CREATE_ALWAYS)!=FR_OK)return false;
    const bool complete=write_exact(&file,data,size);
    const bool closed=sync_close(file);
    return complete&&closed&&read_record(file,path,check,size)==1&&std::memcmp(data,check,size)==0;
}
F10E_STORAGE_ATTR bool M4LabView::storage_idle()const{
    return storage_job_==StorageJob::Idle&&state_!=LabState::Error&&!live_running_&&!rx_enabled_&&!record_open_&&(!owned_||live_quiet_);
}
F10E_STORAGE_ATTR void M4LabView::load_settings(){
    neptun_a05::encode_settings(saved_settings_,0,channel_,reference_,markers_);
    bool found=false,bad=false;
    neptun_a05::SettingsRecord candidate;
    FIL file{};char identity[58];
    if(read_record(file,u"/NEPTUN/AUTHOR.BIN",identity,sizeof(identity))==1)plot.set_identity(identity);
    for(unsigned slot=0;slot<2;++slot){
        unsigned r=read_slot(file,slot,0,candidate.bytes,candidate.size);
        if(!r)r=read_slot(file,slot,2,candidate.bytes,candidate.size);
        if(!r)continue;
        if(r!=1){bad=true;continue;}
        neptun_config::Channel c;neptun_cal::Reference ref;neptun_a05::Markers m;
        if(!neptun_a05::decode_settings(candidate,c,ref,m)){bad=true;continue;}
        if(!found||neptun_a05::newer_generation(neptun_a05::get32(candidate.bytes+4),neptun_a05::get32(saved_settings_.bytes+4))){
            found=true;settings_slot_=slot;saved_settings_=candidate;channel_=c;reference_=ref;reference_.enabled=false;markers_=m;
        }
    }
    if(!found&&bad)set_status("SETTINGS DEFAULT / RF OFF");
}
F10E_STORAGE_ATTR bool M4LabView::save_settings(){
    if(!storage_idle())return false;
    neptun_a05::SettingsRecord next;
    if(!neptun_a05::encode_settings(next,neptun_a05::get32(saved_settings_.bytes+4)+1u,hold_?captured_config_:channel_,reference_,markers_))return false;
    if(neptun_a05::same_payload(next,saved_settings_))return true;
    const unsigned slot=settings_slot_^1u;neptun_a05::SettingsRecord check;
    if(!write_record(slot,0,next.bytes,next.size,check.bytes))return false;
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
    const unsigned mode=unsigned(live_running_||storage_job_!=StorageJob::Idle);
    if(run_label_!=mode){
        run_label_=mode;
        start_button.set_text(mode?"STOP":"START");
    }
}
bool M4LabView::close_record(){
    if(!record_open_)return true;
    record_open_=false;
    return sync_close(buffers_.record_file);
}
bool M4LabView::prepare_grid(bool retain){
    if(!neptun_config::configure_grid(grid_,channel_.start_khz,channel_.stop_khz,
        live_fs(),neptun_config::fft_size(channel_),neptun_config::sweep_width(channel_,record_open_),0))return false;
    tile_index_=0;tile_ready_=false;settling_=false;
    profile_.reset();tune_ticks_=0;plot.take_paint_ticks();
    if(retain&&!plot.trace().geometry_matches(grid_))retain=false;
    return retain?plot.trace().begin_pass():plot.configure_trace(grid_);
}
bool M4LabView::prepare_tile(){
    const auto started=chTimeNow();
    if(!plot.trace().collecting()){
        if(!plot.trace().complete()||!plot.trace().begin_pass())return false;
        tile_index_=0;
    }
    const auto* plan=plot.trace().prepare(tile_index_);
    if(!plan)return false;
    const auto& tile=*plan;
    auto& rx=portapack::receiver_model;
    const bool change=rx.target_frequency()!=tile.center_hz;
    settling_=change||(pretuned_&&!neptun_config_wire::pretune_settled(chTimeNow(),pretuned_at_));
    pretuned_=false;
    if(change){
        // Pinned PRALINE stock spectrum uses this same fast-retune switch.
        // Scope it to a single owned tune; CSV acquisition keeps its old timing.
        const bool fast=neptun_config::fast_wide(channel_,record_open_);
        if(fast)radio::set_fast_retune(true);
        rx.set_target_frequency(tile.center_hz);
        if(fast)radio::set_fast_retune(false);
    }
    if(!tune_checked(tile.center_hz))return false;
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
    if(storage_job_!=StorageJob::Idle||export_lease_.active()||live_running_||setup_||state_==LabState::Error)return;
    if(!valid_live_request()){set_note("MIN SPAN 10 kHz");return;}
    if(const auto* why=live_block_reason()){
        set_messages(why,"");return;
    }
    if(hold_){retain=false;hold_=false;hold_raw_no_=neptun_a05::csv_none;plot.set_channel(channel_);}
    captured_valid_=false;if(!retain)plot.clear();
    const neptun_module::Tile* first_tile=nullptr;
    if(!prepare_grid(retain)||!(first_tile=plot.trace().prepare(0))){
        set_messages("RANGE SETUP ERROR","RETRY");return;
    }
    plot.live_changed();
    if(record_open_){
        neptun_export::CacheHeader header;header.set(channel_,unsigned(grid_.count()));
        if(!write_exact(&buffers_.record_file,&header,sizeof(header))){close_record();set_status("CACHE HEADER ERROR");return;}
    }
    auto& rx=portapack::receiver_model;
    saved_rate_=rx.sampling_rate();
    saved_bandwidth_=rx.baseband_bandwidth();
    saved_mode_=rx.modulation();
    saved_lna_=rx.lna();saved_vga_=rx.vga();
    saved_amp_=rx.rf_amp();saved_center_=rx.target_frequency();
    const auto center=first_tile->center_hz;
    rx.set_target_frequency(center);
    if(rx.target_frequency()!=center){
        rx.set_target_frequency(saved_center_);
        set_messages("RX TUNE SET ERROR","");return;
    }
    ensure_image();
    rx.set_modulation(ReceiverModel::Mode::SpectrumAnalysis);
    rx.set_sampling_rate(live_fs());rx.set_baseband_bandwidth(neptun_config::fast_wide(channel_,record_open_)?15000000u:12000000u);
    rx.set_rf_amp(channel_.amp!=0);rx.set_lna(channel_.lna);rx.set_vga(channel_.vga);rx.set_hidden_offset(0);
    rx.enable();rx_enabled_=true;
    if(!tune_checked(center)){
        disable_live_radio();set_messages("RX MODEL ERROR","");return;
    }
    live_running_=true;state_=LabState::Live;tile_ready_=true;settling_=true;
    if(!record_open_){speed_.reset();plot.message(2,{});}
    set_messages(record_open_?"CSV CAPTURE / RX":"","");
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
    if(!owned_||!live_quiet_||live_request_==UINT32_MAX||live_block_reason()){live_fault();return;}
    const auto* plan=plot.trace().prepare(tile_index_);
    if(!tile_ready_||!plan||!tune_checked(plan->center_hz)){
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
    const auto* current=plot.trace().prepare(tile_index_);
    if(!current||!tune_checked(current->center_hz))return;
    const auto index=tile_index_+1<grid_.count()?tile_index_+1:0;
    int64_t next_center=0;if(!grid_.center(index,next_center))return;
    auto& rx=portapack::receiver_model;
    if(rx.target_frequency()==next_center)return;
    radio::set_fast_retune(true);
    rx.set_target_frequency(next_center);
    radio::set_fast_retune(false);
    if(!tune_checked(next_center))return;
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
    const auto* plan=plot.trace().prepare(tile_index_);
    if(!tile_ready_||!plan){stop_error("RX PLAN / MODEL ERROR");return;}
    const auto& tile=*plan;
    tile_ready_=false;captured_valid_=false;
    if(export_lease_.active()){live_fault("EXPORT BUFFER OWNED");return;}
    neptun_config_wire::Bulk v{};
    bool complete=result==neptun_rx_result::Status::Complete&&
        neptun_config_wire::read_bulk(shared_memory.bb_data.data,live_request_,n,v)&&v.flags==0&&
        neptun_config_wire::copy_bulk(shared_memory.bb_data.data,v,reinterpret_cast<const volatile uint8_t*>(uintptr_t(v.address)),buffers_.captured_bins);
    if(complete){captured_.seq=v.seq;captured_.tick=v.tick;captured_.fft_ticks=v.fft_ticks;}
    if(complete&&!pretuned_&&!tune_checked(tile.center_hz))complete=false;
    if(complete&&!plot.trace().accept(tile_index_,buffers_.captured_bins,n))complete=false;
    if(!complete){
        if(gaps_!=UINT32_MAX)++gaps_;
        disable_live_radio();plot.clear();text_literal(frame_line,"NO VALID FRAME");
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
    plot.live_changed();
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
            else set_messages("NATIVE SAVED / RF OFF","CSV: EXPORT");
            resume_after_storage_=false;
            start_button.focus();return;
        }
    }
    ++tile_index_;
    if(!wide||plot.trace().complete()){
        captured_config_=channel_;captured_valid_=true;
        if(!wide){
            neptun_module::Peak peak{};
            const uint8_t level=plot.spectrum_peak(peak)?peak.sample.level:0;
            captured_diag_.ref=reference_;captured_diag_.seq=captured_.seq;
            captured_diag_.rate=applied_rate_;captured_diag_.model_ok=true;
            captured_diag_.peak_hz=level?neptun_config::rounded_peak_hz(channel_,peak.sample.frequency):0;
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
    disable_live_radio();state_=LabState::Stopped;
    if(recording){hold_capture_=resume_after_storage_=false;captured_valid_=hold_=false;}
    set_messages("",recording?"CSV INCOMPLETE":"");
    if(focus_run)start_button.focus();
}

// The stock editor owns touch, encoder, focus and key rendering. The parent
// retains its backing string until the child is popped. Apply only on a later
// display event, never from a child callback while NavigationView is popping.
__attribute__((noipa,flatten)) void M4LabView::open_keypad(int64_t value){
    char digits[11];const unsigned n=format_number(value,digits);
    if(!n){set_note("INVALID NUMBER");return;}
    number_text_.assign(digits,n);
    plot.keypad_begin();
    text_prompt(nav_,number_text_,11,ENTER_KEYBOARD_MODE_DIGITS,[this](std::string& s){
        const auto hz=neptun_a05::parse_native_number(s.data(),unsigned(s.size()));
        plot.keypad_result(1,hz);
    });
    if(!nav_.set_on_pop([this](){if(!plot.keypad_action())plot.keypad_result(2,-1);})){
        // Fail closed: no edit and no RF restart while the editor is active.
        resume_quick_=false;
        nav_.pop();
        plot.keypad_end();
        visibility();
        set_note("EDITOR NAV ERROR");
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
bool SetupGrid::on_encoder(const EncoderEvent e){owner_.setup_queue(e);return true;}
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
    const auto& font=style().font;
    const Style label{font,Color::black(),Color::cyan()};
#if !defined(NEPTUN_F187_FIELD_PAINTER)
    const Style value{font,Color::black(),Color::yellow()};
    const Style active{font,Color::yellow(),Color::black()};
#endif
    p.fill_rectangle(r,Color::black());
    neptun_export::Line l;
    l.str("SET RF OFF RBW ");l.u32((neptun_config::enbw_millihz(o.hold_?o.captured_config_:c)+500u)/1000u);l.str(" Hz");
    p.draw_string(Point{x,y},label,std::string_view{l.data,l.len});
    for(unsigned i=0;i<C::count;++i){
        const unsigned id=C::field_at(i);
        const int left=x+(C::right(i)?116:0),top=y+16+int(C::row(i))*16;
        const int vx=left+(C::pair(i)?64:144),vw=C::pair(i)?52:88;
#if !defined(NEPTUN_F187_FIELD_PAINTER)
        p.draw_string(Point{left,top},label,local_view(neptun_a05::setup_label(i)));
#endif
        l.len=0;
        const char* literal=nullptr;
        const unsigned bit=neptun_a05::marker_bit(id);
        if(id==4||bit)literal=(id==4?c.amp:bool(o.markers_.mode&bit))?"ON":"OFF";
        else if(id==5)literal=c.hann==0?"RECT":c.hann==1?"HANN":"FLAT TOP";
        else if(id==6||id==10)l.u32(id==6?c.average:neptun_config::fft_size(c));
        else if(id==11)literal="UNCAL";
        else literal="--";
        const bool selected=i==o.setup_cursor_.index&&has_focus();
#if defined(NEPTUN_F187_FIELD_PAINTER)
        draw_field(p,font,left,top,vx,unsigned(vw),selected,false,local_view(neptun_a05::setup_label(i)),literal?local_view(literal):std::string_view{l.data,l.len});
#else
        if(selected)p.fill_rectangle(Rect{vx,top,vw,16},Color::yellow());
        const auto& st=selected?active:value;
        p.draw_string(Point{vx,top},st,literal?local_view(literal):std::string_view{l.data,l.len});
#endif
    }
}
void M4LabView::setup_queue(int d){
    if(!setup_||plot.keypad_active())return;
    d=d>32?32:d< -32?-32:d;setup_delta_+=d;
    if(setup_delta_>32)setup_delta_=32;else if(setup_delta_< -32)setup_delta_=-32;
}
static F10E_STORAGE_ATTR unsigned csv_neighbor(unsigned anchor,int direction,bool include);
void M4LabView::setup_open(){
    if(state_==LabState::Error)return;
    stop_live();if(!storage_idle())return;
    flush_settings();setup_=true;csv_direction_=0;plot.clear_quick();setup_grid.reset();
    if(profile_.valid){
        char label[]="T000 S000 C000 D000 I000 U000";
        for(unsigned i=0;i<6;++i)neptun_mk::fixed_decimal(label+5*i+1,3,profile_.latest[i]);
        setup_result.set(std::string_view{label,sizeof(label)-1});
    }else text_literal(setup_result,neptun_config::wide(channel_)?"CSV: NEW FULL SWEEP":"RF OFF / EDIT");
    setup_return();
}
F10E_UI_ATTR void M4LabView::setup_return(){
    setup_refresh();visibility();setup_grid.focus();
}
F10E_UI_ATTR void M4LabView::invalidate_measurement(const neptun_config::Channel& c){
    captured_valid_=false;plot.set_channel(c);speed_.reset();plot.message(2,{});
}
F10E_UI_ATTR void M4LabView::start_storage(const char* status){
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
F10E_UI_ATTR void M4LabView::edit_setup(int d,bool select,int64_t number){
    if(!setup_||live_running_||record_open_||state_==LabState::Error)return;
    const unsigned id=setup_cursor_.field();
    if(id==11){if(select)text_literal(setup_result,"RF CAL / USE n-RF-CAL");return;}
    if(hold_&&!neptun_a05::marker_bit(id)){text_literal(setup_result,"START LIVE TO EDIT RF");return;}
    auto c=channel_;auto ref=reference_;auto m=markers_;
    if(!neptun_a05::edit_setup_value<false>(c,ref,m,id,d,select,number)){text_literal(setup_result,"INVALID / REF RANGE");return;}
    if(!neptun_config::same_settings(c,channel_)||!neptun_cal::same(ref,reference_)){
        invalidate_measurement(c);text_literal(frame_line,"NO CURRENT FRAME");
    }
    channel_=c;reference_=ref;markers_=m;
    mark_settings_dirty();
    text_literal(setup_result,"RF OFF / EDIT");setup_refresh();
}
// Share the exact filename template and formatting between save and browse.
static constexpr char16_t csv_path_template[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.csv_path"),used))=u"/NEPTUN/MEASUREMENTS/F7_0000.csv";
static F10E_STORAGE_ATTR void csv_filename(char16_t* path,unsigned n,unsigned kind=0){
    std::memcpy(path,csv_path_template,sizeof(csv_path_template));
    char digits[4];neptun_mk::fixed_decimal(digits,4,n);
    for(unsigned i=0;i<4;++i)path[24+i]=char16_t(digits[i]);
    if(kind){path[29]=kind==1?u'n':u't';path[30]=kind==1?u's':u'm';path[31]=u'p';}
}
// One path/open sequence for the existing archive, HOLD and CSV lifecycle.
static __attribute__((noipa)) FRESULT open_measurement(FIL& file,unsigned n,unsigned kind,BYTE mode){
    char16_t path[sizeof(csv_path_template)/sizeof(char16_t)];
    csv_filename(path,n,kind);
    return f_open(&file,reinterpret_cast<const TCHAR*>(path),mode);
}
// Prefer native capture when both export representations share a number.
static F10E_STORAGE_ATTR FRESULT open_archive_file(FIL& file,unsigned n,bool& native){
    native=true;
    const auto rc=open_measurement(file,n,1,FA_READ);
    if(rc!=FR_NO_FILE&&rc!=FR_NO_PATH)return rc;
    native=false;
    return open_measurement(file,n,0,FA_READ);
}
// Session-owned scratch only. Never overwrite a CSV, native archive or prior cache.
F10E_STORAGE_ATTR void M4LabView::discard_archive(){
    archive_ready_=false;
#if defined(NEPTUN_F187_DIRECT_NSP)
    native_index_.reset();native_direct_=false;native_fs_=nullptr;
#endif
    if(archive_write_){f_close(&buffers_.record_file);archive_write_=false;}
    if(archive_no_<neptun_a05::csv_none){
        char16_t path[sizeof(csv_path_template)/sizeof(char16_t)];csv_filename(path,archive_no_,2);
        f_unlink(reinterpret_cast<const TCHAR*>(path));archive_no_=neptun_a05::csv_none;
    }
}
F10E_STORAGE_ATTR bool M4LabView::make_archive(unsigned n){
    discard_archive();archive_rows_=0;
    for(unsigned i=0;i<128;++i){
        const unsigned candidate=(n+i)%10000u;
        const auto rc=open_measurement(buffers_.record_file,candidate,2,FA_WRITE|FA_CREATE_NEW);
        if(rc==FR_OK){archive_no_=candidate;archive_write_=true;return true;}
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
static F10E_STORAGE_ATTR unsigned csv_neighbor(unsigned anchor,int direction,bool include){
    DIR dir{};FILINFO info{};
    if(f_opendir(&dir,reinterpret_cast<const TCHAR*>(u"/NEPTUN/MEASUREMENTS"))!=FR_OK)return neptun_a05::csv_none;
    neptun_a05::CsvChoice choice{anchor,direction,include};
    FRESULT rc;
    while((rc=f_readdir(&dir,&info))==FR_OK&&info.fname[0])
        if(!(info.fattrib&AM_DIR))choice.add(neptun_a05::csv_index(info.fname,true));
    const auto closed=f_closedir(&dir);
    return rc==FR_OK&&closed==FR_OK?choice.result():neptun_a05::csv_none;
}
void M4LabView::browse_csv(int direction){
    using namespace neptun_a05;
    if(record_open_||state_==LabState::Error||storage_job_!=StorageJob::Idle){csv_status("CSV BUSY");return;}
    if(live_running_&&(pending_||!live_quiet_))return;
    const unsigned anchor=csv_pending_.active()?csv_pending_.number:saved_trace_.valid?csv_loaded_no_:csv_off;
    unsigned n=csv_off;
    // Fast adjacent lookup. Only directory names are examined until idle.
    if(anchor<csv_none){
        const unsigned next=csv_first_candidate(anchor,direction,true);
        if(direction<0?next<anchor:next>anchor){
            bool native=false;auto rc=open_archive_file(buffers_.cache_input,next,native);
            if(rc==FR_OK){
                if(f_close(&buffers_.cache_input)!=FR_OK){csv_status("CSV CLOSE ERROR");return;}
                n=next;
            }else if(rc==FR_NO_FILE||rc==FR_NO_PATH)n=csv_with_off(anchor,direction,csv_neighbor(anchor,direction,false));
            else{csv_status("CSV OPEN ERROR");return;}
        }
    }else n=csv_with_off(anchor,direction,csv_neighbor(direction<0?9999u:0u,direction,true));
    csv_pending_.select(n,chTimeNow());
    char label[]="SELECT F7_0000";
    if(n<csv_none){neptun_mk::fixed_decimal(label+10,4,n);csv_status(label);}
    else csv_status("SELECT NONE");
    if(!setup_&&state_!=LabState::Error)setup_save.focus();
}
__attribute__((noipa)) void M4LabView::stage_view(const neptun_config::Channel& c,const neptun_a05::Markers& m){
    target_view_=c;target_markers_=m;
}
__attribute__((noipa)) void M4LabView::adopt_target_view(){
    channel_=target_view_;markers_=target_markers_;
}
__attribute__((noipa)) void M4LabView::attach_saved_reference(){
    plot.reference_trace(&saved_trace_,csv_loaded_no_);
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
    if(opened)f_close(&buffers_.cache_input);
    if(resume_after_storage_){resume_after_storage_=false;measure_live(false,true);}
    csv_status(why);
}
F10E_STORAGE_ATTR bool M4LabView::retire_for_archive(bool resume){
    resume_after_storage_=resume||live_running_;
    if(live_running_)stop_live(false);
    if(storage_idle())return true;
    resume_after_storage_=false;return false;
}
__attribute__((noipa)) neptun_a05::SavedTrace& M4LabView::begin_incoming(const neptun_config::Channel& c){
    auto& incoming=*::new(static_cast<void*>(&buffers_.scratch.incoming)) neptun_a05::SavedTrace{};
    incoming.set_view(c.start_khz,c.stop_khz);
    return incoming;
}
F10E_STORAGE_ATTR bool M4LabView::begin_archive_job(StorageJob job,const neptun_config::Channel& c,neptun_csv_wire::Packet& packet){
    auto& incoming=begin_incoming(c);storage_job_=job;
    if(job==StorageJob::ProjectRef&&!native_direct_){
        incoming.clear_levels();incoming.config=saved_trace_.config;incoming.grid=saved_trace_.grid;incoming.rate=saved_trace_.rate;
        return true;
    }
    if(native_read_){
        neptun_export::CacheHeader header;
        const bool reading=job==StorageJob::ReadCompare;
        if((!reading&&!archive_read_)||!read_raw_header(header)){finish_storage(false);return false;}
        incoming.clear_levels();
        if(reading){
            if(!header.decode(incoming.config,incoming.grid)){finish_storage(false);return false;}
#if defined(NEPTUN_F187_DIRECT_NSP)
            if(native_direct_){
                if(!native_index_.begin(unsigned(incoming.grid.count()))){finish_storage(false);return false;}
                const auto& obj=buffers_.cache_input.obj;
                native_fs_=obj.fs;native_mount_=obj.id;native_cluster_=obj.sclust;
            }else
#endif
            if(!archive_write_){finish_storage(false);return false;}
            incoming.rate=neptun_config::sample_rate(incoming.config);
            export_index_=0;project_end_=unsigned(incoming.grid.count());project_seq_=0;
        }else{
#if defined(NEPTUN_F187_DIRECT_NSP)
            if(native_direct_){
                const auto& obj=buffers_.cache_input.obj;
                if(!native_index_.ready()||obj.fs!=native_fs_||obj.id!=native_mount_||obj.sclust!=native_cluster_){finish_storage(false);return false;}
                native_index_.reset_cache();
            }
#endif
            incoming.config=saved_trace_.config;incoming.grid=saved_trace_.grid;incoming.rate=saved_trace_.rate;
            neptun_export::CacheHeader want;want.set(incoming.config,unsigned(incoming.grid.count()));
            if(!header.matches(want)||!seek_native_range()){finish_storage(false);return false;}
        }
        return true;
    }
    neptun_spectrum::put32(packet.data,c.start_khz);neptun_spectrum::put32(packet.data+4,c.stop_khz);
    if(!csv_rpc(packet,neptun_csv_wire::Begin,packet.data,8)){
        finish_storage(false);return false;
    }
    return true;
}
F10E_STORAGE_ATTR void M4LabView::open_csv(unsigned n){
    if(storage_job_!=StorageJob::Idle||record_open_||state_==LabState::Error)return;
    if(n==neptun_a05::csv_off){archive_ready_=false;if(storage_idle())discard_archive();saved_trace_.reset();plot.reference_trace(nullptr);csv_status("REF NONE");return;}
    if(n>=neptun_a05::csv_none)return;
    // Keep LIVE running throughout name selection. Only the selected payload
    // needs the existing exclusive, physically retired M4 parser.
    if(!retire_for_archive(false))return;
    const auto rc=open_archive_file(buffers_.cache_input,n,native_read_);
    if(rc!=FR_OK){archive_open_error("CSV OPEN ERROR",false);return;}
    csv_open_no_=uint16_t(n);
    if(!f_size(&buffers_.cache_input)||f_size(&buffers_.cache_input)>710u*2048u*96u+8192u||live_block_reason()){
        archive_open_error("CSV INVALID / SIZE",true);return;
    }
#if defined(NEPTUN_F187_DIRECT_NSP)
    if(native_read_){discard_archive();native_direct_=true;}
    else
#endif
    if(!make_archive(n)){
        archive_open_error("CACHE CREATE ERROR",true);return;
    }
    if(!native_read_)ensure_image();neptun_csv_wire::Packet packet{};
    if(!begin_archive_job(StorageJob::ReadCompare,channel_,packet))return;
    start_storage("CSV READ / RF OFF");
}
F10E_STORAGE_ATTR void M4LabView::project_reference(const neptun_config::Channel& c,const neptun_a05::Markers& m,bool resume){
    if(!archive_ready_||storage_job_!=StorageJob::Idle||record_open_||state_==LabState::Error)return;
    if(hold_&&(c.start_khz<captured_config_.start_khz||c.stop_khz>captured_config_.stop_khz)){set_note("HOLD OUTSIDE CAPTURE");return;}
    if(!retire_for_archive(resume))return;
    stage_view(c,m);staged_ref_.valid=false;
    native_read_=saved_trace_.native;
    auto& file=buffers_.cache_input;
#if defined(NEPTUN_F187_DIRECT_NSP)
    if(native_direct_)archive_read_=open_measurement(file,csv_loaded_no_,1,FA_READ)==FR_OK;
#endif
    neptun_csv_wire::Packet packet{};
    if(!begin_archive_job(StorageJob::ProjectRef,c,packet))return;
#if defined(NEPTUN_F187_DIRECT_NSP)
    if(native_direct_){
        if(export_index_==project_end_)finish_storage(true);
        else start_storage("ARCHIVE VIEW / RF OFF");
        return;
    }
#endif
    auto& incoming=buffers_.scratch.incoming;
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
    const auto rate_khz=incoming.rate/1000u;
    const auto first=archive_layout_.lower_uniform(incoming.grid,incoming.view_lo,rate_khz),end=archive_layout_.lower_uniform(incoming.grid,incoming.view_hi,rate_khz);
#else
    const auto first=archive_layout_.lower(incoming.grid,incoming.low()),end=archive_layout_.lower(incoming.grid,incoming.high());
#endif
    if(first>end||end>archive_rows_||archive_layout_.total!=archive_rows_){finish_storage(false);return;}
    if(first==end){archive_pos_=archive_end_=first;finish_storage(true);return;}
    constexpr unsigned size=neptun_a05::archive_block_size;
    archive_pos_=first&~(size-1u);archive_end_=(end+size-1u)&~(size-1u);
    if(archive_end_>archive_rows_)archive_end_=archive_rows_;
    archive_read_=open_measurement(file,archive_no_,2,FA_READ)==FR_OK;
    if(!archive_read_||f_size(&file)!=(archive_rows_+size-1u)/size*sizeof(neptun_a05::ArchiveBlock)||
       f_lseek(&file,archive_pos_/size*sizeof(neptun_a05::ArchiveBlock))!=FR_OK){finish_storage(false);return;}
    start_storage("ARCHIVE VIEW / RF OFF");
}
bool M4LabView::publish_hold(){
    auto& incoming=buffers_.scratch.incoming;incoming.valid=true;
    if(!plot.restore_hold(incoming,target_view_))return false;
    adopt_target_view();plot.set_markers(markers_);
    if(staged_ref_.valid){saved_trace_=staged_ref_;staged_ref_.valid=false;attach_saved_reference();}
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
    auto& incoming=begin_incoming(c);
    incoming.clear_levels();incoming.config=captured_config_;incoming.grid=grid_;
    incoming.rate=neptun_config::sample_rate(captured_config_);
    if(!neptun_config::wide(captured_config_)){
        const bool ok=incoming.project_tile(0,buffers_.captured_bins,grid_.fft())&&publish_hold();
        if(!ok)hold_error("HOLD INVALID");else buffers_.scratch.output[0]=0;return;
    }
    if(hold_raw_no_>=neptun_a05::csv_none){hold_error("HOLD NO CACHE");return;}
    if(!open_hold_raw()){hold_error("HOLD CACHE INVALID");return;}
    if(!seek_native_range()||export_index_==project_end_){f_close(&buffers_.cache_input);hold_error("HOLD CACHE INVALID");return;}
    storage_job_=StorageJob::ProjectHold;start_storage("HOLD VIEW / RF OFF");
}
// Same checked half-open tile range for a captured HOLD and a native archive.
F10E_STORAGE_ATTR bool M4LabView::seek_native_range(){
    const auto& incoming=buffers_.scratch.incoming;const auto& g=incoming.grid;
    auto& file=buffers_.cache_input;
    const unsigned stride=sizeof(neptun_export::CacheTile)+g.fft();
    project_seq_=0;
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
    if(!neptun_a05::raw_tile_range_khz(g,incoming.view_lo,incoming.view_hi,export_index_,project_end_))return false;
#else
    const int64_t lo=neptun_mk::khz_hz(incoming.view_lo),hi=neptun_mk::khz_hz(incoming.view_hi);
    if(!neptun_a05::raw_tile_range(g,lo,hi,export_index_,project_end_))return false;
#endif
    return export_index_==project_end_||f_lseek(&file,sizeof(neptun_export::CacheHeader)+export_index_*stride)==FR_OK;
}

F10E_STORAGE_ATTR bool M4LabView::open_hold_raw(){
    auto& file=buffers_.cache_input;
    if(open_measurement(file,hold_raw_no_,1,FA_READ)!=FR_OK)return false;
    neptun_export::CacheHeader got,want;want.set(captured_config_,unsigned(grid_.count()));
    const bool ok=read_raw_header(got)&&got.matches(want);
    if(!ok)f_close(&file);
    return ok;
}
bool M4LabView::export_cache(){
    if(rx_enabled_||live_running_||pending_||!live_quiet_||record_open_||storage_job_!=StorageJob::Idle||!open_hold_raw())return false;
    storage_job_=StorageJob::Wide;export_index_=0;
    record_open_=open_measurement(buffers_.record_file,csv_file_no_,0,FA_WRITE|FA_CREATE_NEW)==FR_OK;
    bool ok=record_open_;
    FileSink sink{&buffers_.record_file,buffers_.scratch.output};
    if(ok)ok=recording_.begin<FileSink,true>(sink,grid_,captured_config_)&&sink.flush();
    if(!ok){finish_storage(false);return false;}
    sync_run_button();set_messages("CSV EXPORT / RF OFF","");return true;
}
F10E_STORAGE_ATTR bool M4LabView::read_raw_header(neptun_export::CacheHeader& header){
    auto& file=buffers_.cache_input;
    return read_exact(file,&header,sizeof(header))&&header.valid_extent(f_size(&file));
}
// Single raw reader for HOLD, NSP and CSV export. Keep any valid narrow
// capture intact; the exclusive archive job may borrow its 128B block instead.
#if defined(NEPTUN_F187_DIRECT_NSP)
// Revalidate only the relevant group of original headers against its pinned
// digest; restore the file position before reading the selected payload.
F10E_STORAGE_ATTR bool M4LabView::check_native_tile(unsigned n,uint32_t digest){
    auto& file=buffers_.cache_input;const auto position=f_tell(&file);
    bool moved=false;
    const bool ok=native_index_.check(export_index_,digest,[&](unsigned i,uint32_t& expected){
        moved=true;neptun_export::CacheTile t;
        if(f_lseek(&file,sizeof(neptun_export::CacheHeader)+i*(sizeof(t)+n))!=FR_OK||
           !read_exact(file,&t,sizeof(t))||t.index!=i||!t.seq)return false;
        expected=t.digest;return true;
    });
    const bool restored=!moved||f_lseek(&file,position)==FR_OK;
    return ok&&restored;
}
#endif
F10E_STORAGE_ATTR bool M4LabView::read_hold_tile(unsigned n,neptun_a05::SavedTrace* incoming,uint8_t* scratch){
    if(export_lease_.active())return false;
    auto& tile=buffers_.export_tile;
    neptun_module::Tile span{};
    if(n<256u||n>2048u||(n&127u)||
       (incoming&&(!incoming->grid.tile(export_index_,span)||n!=incoming->grid.fft()))||
       !read_exact(buffers_.cache_input,&tile,sizeof(tile))||tile.index!=export_index_||!tile.seq||
       (incoming&&project_seq_&&(project_seq_==UINT32_MAX||tile.seq!=project_seq_+1u)))return false;
    const bool copy=incoming&&storage_job_==StorageJob::ReadCompare&&!native_direct_;
#if defined(NEPTUN_F187_DIRECT_NSP)
    if(incoming&&storage_job_==StorageJob::ProjectRef&&native_direct_&&!check_native_tile(n,tile.digest))return false;
#endif
    if(copy&&!archive_write_)return false;
    const bool protect=incoming&&captured_valid_&&!neptun_config::wide(captured_config_);
    const unsigned chunk=protect?neptun_a05::archive_block_size:n;
    uint8_t* bins=protect?scratch:buffers_.captured_bins;
    if(!bins)return false;
    uint32_t h=neptun_export::CacheTile::hash_seed(tile.index,tile.seq,tile.tick,n);
    for(unsigned k=0;k<n;k+=chunk){
        if(!read_exact(buffers_.cache_input,bins,chunk))return false;
        h=neptun_export::CacheTile::hash_bytes(h,bins,chunk);
        if(incoming&&!incoming->project_slice(export_index_,span,k,bins,chunk))return false;
        if(copy){
            const unsigned a=k>span.first?k:span.first,b=k+chunk<span.end?k+chunk:span.end;
            if(a<b&&!cache_rows(bins+a-k,b-a))return false;
        }
    }
    if(h!=tile.digest)return false;
#if defined(NEPTUN_F187_DIRECT_NSP)
    if(incoming&&storage_job_==StorageJob::ReadCompare&&native_direct_&&!native_index_.append(export_index_,tile.digest))return false;
#endif
    if(incoming)project_seq_=tile.seq;
    return true;
}
__attribute__((noipa)) bool M4LabView::acquire_export(unsigned n,uint32_t seq,uint32_t tick,uint32_t tile){
    if(!export_lease_.acquire(buffers_.captured_bins,n,seq,tick,tile))return false;
    export_token_=export_lease_.token();return true;
}
F10E_STORAGE_ATTR void M4LabView::release_export(){
    export_lease_.release();export_token_=0;
}
F10E_STORAGE_ATTR M4LabView::StorageStep M4LabView::storage_slice(StorageJob job,unsigned export_count){
    const bool reading=job==StorageJob::ReadCompare;
    if(job==StorageJob::ProjectHold||(reading&&native_read_)||(job==StorageJob::ProjectRef&&native_direct_)){
        auto& incoming=buffers_.scratch.incoming;
        uint8_t scratch[neptun_a05::archive_block_size];
        if(!read_hold_tile(incoming.grid.fft(),&incoming,scratch))return StorageStep::Error;
        if(++export_index_==project_end_)return StorageStep::Complete;
    }else if(reading){
        neptun_csv_wire::Packet packet{};UINT n=0;
        if(f_read(&buffers_.cache_input,packet.data,sizeof packet.data,&n)!=FR_OK)return StorageStep::Error;
        if(!n)return StorageStep::Complete;
        if(!csv_rpc(packet,neptun_csv_wire::Feed,packet.data,n)||!cache_rows(packet.data+1,packet.n-1u))return StorageStep::Error;
    }else if(job==StorageJob::ProjectRef){
        constexpr unsigned size=neptun_a05::archive_block_size;
        auto& block=buffers_.archive_block;
        if(!read_exact(buffers_.cache_input,&block,sizeof(block))||block.digest!=block.hash(archive_pos_/size))return StorageStep::Error;
        const unsigned n=archive_end_-archive_pos_<size?archive_end_-archive_pos_:size;
        if(!archive_layout_.project(buffers_.scratch.incoming,archive_pos_,block.bins,n))return StorageStep::Error;
        archive_pos_+=n;
        if(archive_pos_==archive_end_)return StorageStep::Complete;
    }else{
        if(rx_enabled_||live_running_||pending_||(owned_&&!live_quiet_))return StorageStep::Error;
        FileSink sink{&buffers_.record_file,buffers_.scratch.output};
        bool ok;
        if(job==StorageJob::Wide){
            const unsigned n=grid_.fft();
            ok=recording_.partial()||read_hold_tile(n);
            if(ok&&!recording_.partial())ok=acquire_export(n,buffers_.export_tile.seq,buffers_.export_tile.tick,export_index_);
            if(ok)ok=recording_.append<FileSink,true,true>(sink,export_index_,buffers_.captured_bins,n,
                buffers_.export_tile.seq,buffers_.export_tile.seq,buffers_.export_tile.tick,64,&export_lease_,export_token_);
            if(ok&&!recording_.partial()){release_export();++export_index_;}
        }else{
            ok=captured_valid_;
            if(ok&&!export_index_)ok=acquire_export(export_count,captured_.seq,captured_.tick,0);
            if(ok)ok=neptun_export::encode<FileSink,false,true>(sink,captured_config_,captured_,buffers_.captured_bins,&captured_diag_,nullptr,export_index_,64,&export_lease_,export_token_);
            export_index_+=64;
        }
        if(!ok||!sink.flush())return StorageStep::Error;
        if(export_index_>=export_count){
            return StorageStep::Complete;
        }
    }
    return StorageStep::Continue;
}
F10E_STORAGE_ATTR void M4LabView::storage_step(){
    const auto job=storage_job_;
    if(job==StorageJob::Idle)return;
    const bool reading=job==StorageJob::ReadCompare;
    const unsigned export_count=job==StorageJob::Wide?unsigned(grid_.count()):neptun_config::fft_size(captured_config_);
    const auto started=chTimeNow();
    for(unsigned pass=0;pass<64u;++pass){
        const auto result=storage_slice(job,export_count);
        if(result!=StorageStep::Continue){finish_storage(result==StorageStep::Complete);return;}
        if(chTimeNow()-started>=MS2ST(8))break;
    }
    if(job==StorageJob::ProjectHold||job==StorageJob::ProjectRef)return;
    const unsigned pct=reading?unsigned(f_tell(&buffers_.cache_input))/(unsigned(f_size(&buffers_.cache_input))/100u+1u):
        export_index_*100u/export_count;
    neptun_export::Line l;l.str("CSV ");l.u32(pct);l.ch('%');plot.message(1,std::string_view{l.data,l.len});
}
F10E_STORAGE_ATTR void M4LabView::finish_storage(bool ok){
    release_export();
    const auto job=storage_job_;
    if(job==StorageJob::Idle)return;
    const bool reading=job==StorageJob::ReadCompare,projecting=job==StorageJob::ProjectRef;
    const bool read_job=reading||projecting;
    if(job!=StorageJob::Narrow&&(!projecting||archive_read_)){const auto closed=f_close(&buffers_.cache_input);ok=ok&&closed==FR_OK;}
    archive_read_=false;
    if(job==StorageJob::ProjectHold){
        storage_job_=StorageJob::Idle;
        if(ok)ok=publish_hold();
        buffers_.scratch.output[0]=0;sync_run_button();
        if(!ok){staged_ref_.valid=false;set_note("HOLD CACHE INVALID");}
        return;
    }
    if(read_job){
        using namespace neptun_csv_wire;
        Packet packet{};
        auto& incoming=buffers_.scratch.incoming;
        if(ok&&(native_direct_||(reading&&native_read_)))ok=export_index_==project_end_;
        if(ok&&projecting&&!native_direct_)ok=archive_pos_==archive_end_;
        if(ok&&reading&&!native_read_){
            ok=csv_rpc(packet,Finish)&&packet.n==5&&neptun_spectrum::get32(packet.data+1)==archive_rows_&&csv_rpc(packet,Meta)&&decode_meta(incoming,packet);
            for(uint8_t page=0;ok&&page_size(page);++page)
                ok=csv_rpc(packet,Page,&page,1)&&decode_page(incoming,packet,page);
        }
        if(reading){
            if(ok&&!native_direct_)ok=archive_layout_.setup(incoming.grid)&&archive_layout_.total==archive_rows_&&cache_rows(nullptr,0,true);
#if defined(NEPTUN_F187_DIRECT_NSP)
            if(native_direct_&&ok)ok=native_index_.seal();
#endif
            if(archive_write_){
                if(ok)ok=f_size(&buffers_.record_file)==(archive_rows_+neptun_a05::archive_block_size-1u)/neptun_a05::archive_block_size*sizeof(neptun_a05::ArchiveBlock);
                const bool closed=sync_close(buffers_.record_file);archive_write_=false;ok=ok&&closed;
            }
            archive_ready_=ok;
        }
        if(reading&&!native_read_&&!ok&&owned_&&live_quiet_&&csv_request_&&!csv_rpc(packet,Abort))ok=false;
        if(owned_&&!live_quiet_){archive_ready_=false;buffers_.scratch.output[0]=0;storage_job_=StorageJob::Idle;live_fault();return;}
        if(ok){
            incoming.native=reading?native_read_:saved_trace_.native;
            incoming.valid=true;
            ok=incoming.view_matches(projecting?target_view_:channel_);
        }
        if(!ok)discard_archive();
        else{
            if(projecting&&hold_&&(channel_.start_khz!=target_view_.start_khz||channel_.stop_khz!=target_view_.stop_khz)){
                staged_ref_=incoming;
                buffers_.scratch.output[0]=0;storage_job_=StorageJob::Idle;
                resume_after_storage_=false;sync_run_button();project_hold(target_view_,target_markers_);return;
            }
            if(projecting&&!hold_&&!neptun_config::same_settings(channel_,target_view_)){
                adopt_target_view();invalidate_measurement(channel_);plot.set_markers(markers_);
                mark_settings_dirty();
            }
            saved_trace_=incoming;
            if(reading)csv_loaded_no_=csv_open_no_;
            attach_saved_reference();
        }
        // Read-stage object is trivially destructible. Array assignment
        // activates the output scratch before another write operation.
        buffers_.scratch.output[0]=0;
    }else{
        if(ok&&job==StorageJob::Wide){
            FileSink sink{&buffers_.record_file,buffers_.scratch.output};
            ok=recording_.finish(sink)&&sink.flush();
        }
        const bool closed=close_record();ok=ok&&closed;
    }
    storage_job_=StorageJob::Idle;
    if(!read_job){plot.clear_quick();csv_direction_=0;}sync_run_button();
    const bool resume=resume_after_storage_;resume_after_storage_=false;
    if(resume&&(ok||(read_job&&state_!=LabState::Error)))measure_live(!read_job,reading||!ok);
    if(!ok)set_messages(read_job?"CSV READ STOP / INVALID":"CSV INCOMPLETE","");
    else if(read_job)set_messages("","");
    else csv_file_note(true);
    if(setup_)setup_grid.focus();
    else if(!read_job)start_button.focus();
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
        if(!export_cache())csv_status("HOLD SAVE ERROR");
        return;
    }
    // Explicit operator SAVE only. FA_CREATE_NEW never truncates an existing path.
    if(!ensure_dir(u"/NEPTUN")||!ensure_dir(u"/NEPTUN/MEASUREMENTS")){csv_status("SD DIR ERROR");return;}
    FRESULT rc=FR_EXIST;
    // Bounded collision search; every open is exclusive.
    for(unsigned attempt=0;attempt<128&&file_no_<10000u;++attempt,++file_no_){
        bool native=false;const auto exists=open_archive_file(buffers_.record_file,file_no_,native);
        if(exists==FR_OK){if(f_close(&buffers_.record_file)!=FR_OK){csv_status("SD CLOSE ERROR");return;}continue;}
        if(exists!=FR_NO_FILE&&exists!=FR_NO_PATH){csv_status("SD OPEN ERROR");return;}
        rc=open_measurement(buffers_.record_file,file_no_,wide?1u:0u,FA_WRITE|FA_CREATE_NEW);
        if(rc!=FR_EXIST)break;
    }
    if(rc!=FR_OK){csv_status(rc==FR_EXIST?"NAME LIMIT / RETRY":"SD OPEN ERROR");return;}
    csv_file_no_=file_no_;++file_no_;record_open_=true;
    if(wide){
        setup_=false;plot.invalidate();visibility();measure_live();
        if(!live_running_){close_record();hold_capture_=resume_after_storage_=false;csv_status("CSV START ERROR");}
        return;
    }
    storage_job_=StorageJob::Narrow;export_index_=0;
    start_storage("CSV EXPORT / RF OFF");
}
F10E_STORAGE_ATTR void M4LabView::csv_file_note(bool saved){
    char label[]="SAVED F7_0000.csv";
    neptun_mk::fixed_decimal(label+9,4,saved?csv_file_no_:csv_loaded_no_);
    csv_status(saved?label:label+6);
}

static __attribute__((noipa)) void six_digits(char* d,uint32_t n){
    if(n>999999)n=999999;
    neptun_mk::fixed_decimal(d,6,n);
}
bool M4LabView::channel_empty() const {
    return neptun_spectrum::empty(shared_memory.bb_data.data);
}
F10E_UI_ATTR void M4LabView::show_speed(){
    const auto ms=speed_.complete(chTimeNow());
    if(!ms)return;
    const auto span=channel_.stop_khz-channel_.start_khz;
    neptun_export::Line l;l.str("SWT ");l.u32(ms);l.str("ms R ");
    if(span>=ms){l.u32(span/ms);l.str("MHz/s");}
    else{l.u32(span*1000u/ms);l.str("kHz/s");}
    plot.message(2,std::string_view{l.data,l.len});
}
F10E_UI_ATTR void M4LabView::show_frame(uint32_t fft_ticks){
    if(seq_!=UINT32_MAX)++seq_;
    char label[]="F000000 D000000 G000000 P0000";
    six_digits(label+1,seq_);six_digits(label+9,fft_ticks);six_digits(label+17,gaps_);
    // Finite-only producer never publishes a ring-prefetch result.
    frame_line.set(std::string_view{label,sizeof(label)-1});
}
void M4LabView::shutdown_owned(){
    resume_after_storage_=false;hold_capture_=false;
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
F10E_UI_ATTR void M4LabView::quick_apply(const neptun_config::Channel& c,const neptun_a05::Markers& m,bool resume){
    if(state_==LabState::Error||record_open_)return;
    if(hold_){
        if(!neptun_config::same_acquisition(c,captured_config_)){set_note("START LIVE TO EDIT RF");return;}
        if(c.start_khz!=channel_.start_khz||c.stop_khz!=channel_.stop_khz){
            if(saved_trace_.valid){if(archive_ready_)project_reference(c,m,false);else set_note("RESELECT CSV");}
            else project_hold(c,m);
            return;
        }
        channel_=c;markers_=m;plot.set_quick_channel(c);plot.set_markers(m);plot.focus();return;
    }
    if(!neptun_config::valid_live_request(c)){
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
    const bool changed=!neptun_config::same_settings(channel_,c);
    if(saved_trace_.valid&&(c.start_khz!=channel_.start_khz||c.stop_khz!=channel_.stop_khz)){
        if(archive_ready_)project_reference(c,m,resume);else set_note("RESELECT CSV");return;
    }
    if(changed&&live_running_){disable_live_radio();state_=LabState::Stopped;}
    channel_=c;markers_=m;reference_=ref;plot.set_markers(m);
    if(changed)invalidate_measurement(c);
    else plot.set_quick_channel(c);
    mark_settings_dirty();
    if(resume&&!live_running_)measure_live(false);
    refresh_reference();plot.focus();
}
#if defined(NEPTUN_F18_KEYPAD_INLINE)
__attribute__((always_inline)) inline
#else
__attribute__((noipa))
#endif
void M4LabView::sample_keypad(){
    const unsigned action=plot.keypad_action();
    if(!action)return;
    const int64_t hz=plot.keypad_hz();plot.keypad_end();
    visibility();
    if(setup_){if(action==1&&hz>=0)edit_setup(0,false,hz);else if(action==1)text_literal(setup_result,"INVALID NUMBER");if(setup_)setup_grid.focus();}
    else{
        auto c=channel_;auto m=markers_;
        const bool valid=action!=1||neptun_a05::apply_quick_number(c,m,plot.quick_id(),hz)==neptun_a05::NumberResult::Ok;
        if(action==1&&valid)quick_apply(c,m,resume_quick_);
        else{if(resume_quick_)measure_live(false);if(!valid)set_note("INVALID / EXACT GRID");plot.focus();}
        resume_quick_=false;
    }
}
void M4LabView::sample(){
    if(splash_pending_){
        if(plot.splash_active()){plot.focus_splash();return;}
        splash_pending_=false;plot.clear_quick();plot.set_parent_rect({4,0,232,276});visibility();start_button.focus();return;
    }
    if(storage_job_!=StorageJob::Idle){storage_step();return;}
    if(plot.keypad_active()){sample_keypad();return;}
    if(setup_){
        const int d=setup_delta_;const bool edit=setup_select_;setup_delta_=0;setup_select_=false;
        if(d)edit_setup(d,false);
        if(edit&&setup_&&!plot.keypad_active())edit_setup(0,true);
        if(!plot.keypad_active())flush_due();
        return;
    }
    if(!setup_){
        if(csv_direction_&&(!live_running_||(!pending_&&live_quiet_))){const int direction=csv_direction_;csv_direction_=0;browse_csv(direction);return;}
        const int d=plot.take_delta();const bool edit=plot.take_edit();
        if((d||edit)&&state_!=LabState::Error){
            if(csv_pending_.active()){csv_pending_.cancel();set_note("");}
            if(record_open_)set_note("STOP CSV FIRST");
            else if(edit){
                resume_quick_=live_running_;
                if(live_running_){stop_live(false);if(live_running_)return;}
                open_keypad(neptun_a05::quick_value(channel_,markers_,plot.quick_id()));return;
            }else{
                auto c=channel_;auto m=markers_;
                const auto* bounds=hold_?&captured_config_:
                    !live_running_&&!captured_valid_&&saved_trace_.valid&&
                    saved_trace_.config.stop_khz-saved_trace_.config.start_khz>=neptun_config::min_live_span_khz?&saved_trace_.config:nullptr;
                if(neptun_a05::adjust_quick(c,m,plot.quick_id(),d,bounds?bounds->start_khz:0,
                    bounds?bounds->stop_khz:neptun_config::max_khz,hold_?1u:neptun_config::min_live_span_khz,bounds!=nullptr))quick_apply(c,m,live_running_);
                else if(saved_trace_.valid)refresh_reference();
            }
        }
        if(!csv_direction_&&csv_pending_.due(chTimeNow(),MS2ST(2000))){
            const unsigned n=csv_pending_.number;csv_pending_.cancel();open_csv(n);return;
        }
        if(!live_running_)flush_due();
    }
    // Normal progress is completion-driven; this only recovers a lost wakeup.
    if(live_running_&&pending_)finish_live();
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
