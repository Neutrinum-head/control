// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "native_controls.hpp"
#include "native_raster.hpp"
// csv_wire.hpp is included by the application before this header.
#define NEPTUN_CSV_CLIENT
#include "native_csv_service.hpp"
#undef NEPTUN_CSV_CLIENT
#ifndef F10E_MATH_ATTR
#if defined(NEPTUN_F10E_IPA_MATH)
#define F10E_MATH_ATTR __attribute__((noinline,noclone))
#else
#define F10E_MATH_ATTR __attribute__((noipa))
#endif
#endif
namespace neptun_cal {
using neptun_khz::Reference;
using neptun_khz::Diagnostic;
inline bool same(const Reference& a,const Reference& b){return a.khz==b.khz&&a.input_dbm==b.input_dbm&&a.enabled==b.enabled;}
}
namespace neptun_a05 {
using neptun_khz::Markers;
using neptun_khz::NumberResult;
using neptun_khz::quick_value;
using neptun_khz::apply_quick_number;
using neptun_khz::keep_markers_visible;
using neptun_khz::parse_native_number;
using neptun_khz::format_native_number;
using neptun_khz::settings_valid;
using neptun_khz::SettingsRecord;
using neptun_khz::encode_settings;
using neptun_khz::decode_settings;
using neptun_khz::get32;
using neptun_khz::newer_generation;
using neptun_khz::same_payload;
using neptun_khz::ArchiveBlock;
using neptun_khz::archive_block_size;
using SavedTrace=neptun_khz::RpcTrace;
using neptun_khz::ColumnRun;
using neptun_khz::plot_y;
using neptun_khz::marker_column;
using neptun_khz::marker_sample;
using neptun_khz::raster_columns;
using neptun_khz::saved_runs;
constexpr unsigned plot_width=neptun_khz::columns,plot_max_height=208;
constexpr uint8_t no_row=255;
static constexpr uint8_t quick_fields[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.quick_fields"),used))={0,8,9,1,15,7,17,19,3,18,24,2};
constexpr unsigned quick_count=12,field_count=25;
constexpr unsigned visible_quick_field(unsigned ordinal,const Markers&){return ordinal<quick_count?quick_fields[ordinal]:field_count;}
struct QuickGeometry {uint8_t x,y4,width;};
static constexpr QuickGeometry quick_geometry[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.quick_geometry"),used))={{0,0,77},{77,0,77},{154,0,78},{0,2,77},{77,2,77},{154,2,78},{0,61,77},{77,61,77},{154,61,78},{0,65,77},{77,65,77},{154,65,78}};
constexpr unsigned quick_x(unsigned i){return quick_geometry[i].x;}
constexpr unsigned quick_y(unsigned i){return unsigned(quick_geometry[i].y4)*4u;}
constexpr unsigned quick_width(unsigned i){return quick_geometry[i].width;}
constexpr unsigned quick_height(unsigned i){return i<6?8u:16u;}
constexpr unsigned quick_hit(int x,int y){return x<0||x>=232||y<0?12u:y<16?unsigned(y/8*3+(x>=154?2:x>=77?1:0)):y>=244&&y<276?unsigned(6+(y-244)/16*3+(x>=154?2:x>=77?1:0)):12u;}
static constexpr char quick_labels[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.quick_labels"),used))="START\0" "CTR\0" "STEP\0" "END\0" "SPAN\0" "BASE\0" "M1:\0" "H1:\0" "VGA:\0" "M2:\0" "H2:\0" "LNA:\0";
static constexpr uint8_t quick_offsets[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.quick_offsets"),used))={0,6,10,15,19,24,29,33,37,42,46,50};
inline const char* quick_label(unsigned ordinal){return quick_labels+quick_offsets[ordinal<quick_count?ordinal:quick_count-1];}
// Display only. Exact keypad, bin, stored kHz and cursor coordinates unchanged.
__attribute__((noipa)) inline unsigned display_frequency(uint32_t hz100,char* out,bool step=false){
    const bool khz=hz100<(step?100u:10000u);
    const uint32_t hundredths=khz?hz100*10u:(hz100+50u)/100u;
    char d[4];neptun_mk::fixed_decimal(d,4,hundredths/100u);
    unsigned first=0;while(first<3&&d[first]=='0')++first;
    unsigned p=4-first;for(unsigned i=0;i<p;++i)out[i]=d[first+i];
    out[p++]='.';neptun_mk::fixed_decimal(out+p,2,hundredths%100u);p+=2;
    out[p++]=khz?'k':'M';out[p++]='H';out[p++]='z';return p;
}
constexpr unsigned marker_bit(unsigned id){return id==16?1u:id>=20&&id<=23?2u<<(id-20):0u;}
inline int32_t bound_view(int32_t v,int32_t lo,int32_t hi){return v<lo?lo:v>hi?hi:v;}
// Qualified F17.6 pan/zoom arithmetic, unchanged in its kHz domain.
F10E_MATH_ATTR inline bool adjust_view(neptun_config::Channel& c,unsigned id,int delta,uint32_t low,uint32_t high,uint32_t minimum){
    if(high<=low||high>neptun_config::max_khz||!minimum)return false;
    const int32_t lo=int32_t(low),hi=int32_t(high),available=hi-lo;
    const int32_t smallest=minimum>uint32_t(available)?available:int32_t(minimum);
    const int32_t width=bound_view(int32_t(c.stop_khz-c.start_khz),smallest,available);
    int32_t a=bound_view(int32_t(c.start_khz),lo,hi-width),b=a+width;
    const int32_t change=delta*int32_t(c.step_khz);
    if(id==0)a=bound_view(a+change,lo,b-smallest);
    else if(id==1)b=bound_view(b+change,a+smallest,hi);
    else if(id==8){a=bound_view(a+change,lo,hi-width);b=a+width;}
    else if(id==15){const int32_t w=bound_view(width+change,smallest,available),twice=a+b;a=bound_view((twice-w+(twice&1))/2,lo,hi-w);b=a+w;}
    else return false;
    if(c.start_khz==uint32_t(a)&&c.stop_khz==uint32_t(b))return false;
    c.start_khz=uint32_t(a);c.stop_khz=uint32_t(b);return true;
}
template<bool Legacy=true> F10E_MATH_ATTR inline bool adjust_quick(neptun_config::Channel& c,Markers& m,unsigned id,int delta,uint32_t lo=0,uint32_t hi=neptun_config::max_khz,uint32_t minimum=neptun_config::min_span){
    if(id>=field_count||!neptun_khz::quick_field(id)||!neptun_config::valid_request(c)||!delta)return false;
    if(delta>32)delta=32;else if(delta< -32)delta=-32;
    if constexpr(Legacy){
        if(id==0||id==1||id==8||id==15){if(!adjust_view(c,id,delta,lo,hi,minimum))return false;keep_markers_visible(c,m);return true;}
        if(id==17||id==18){if(!neptun_khz::adjust_marker(c,m,id,delta))return false;keep_markers_visible(c,m);return true;}
    }else{(void)lo;(void)hi;(void)minimum;}
    const int sign=delta>0?1:-1;auto next=c;auto mark=m;
    for(unsigned n=0;n<unsigned(delta>0?delta:-delta);++n){
        if(id==19||id==24){auto& level=id==19?mark.level:mark.level2;const int v=int(level)+sign;if(v<=0&&v>=-int(next.depth))level=int8_t(v);}
        else{auto candidate=next;neptun_config::edit_draft(candidate,id,sign);if(!neptun_config::valid_request(candidate))break;next=candidate;}
    }
    keep_markers_visible(next,mark);c=next;m=mark;return true;
}
// Runtime range editing for all four mutually dependent fields. Keep the
// untouched edge unless the minimum span would be violated; move it then.
F10E_MATH_ATTR inline bool set_view_value(neptun_config::Channel& c,unsigned id,int32_t value2,uint32_t low,uint32_t high,uint32_t minimum){
    if(high<=low||high>neptun_config::max_khz||!minimum||high-low<minimum)return false;
    const int32_t lo=int32_t(low),hi=int32_t(high),mn=int32_t(minimum);
    const int32_t width=bound_view(int32_t(c.stop_khz-c.start_khz),mn,hi-lo);
    int32_t a=bound_view(int32_t(c.start_khz),lo,hi-width),b=a+width;
    if(id==0){a=bound_view(value2/2,lo,hi-mn);if(b<a+mn)b=a+mn;}
    else if(id==1){b=bound_view(value2/2,lo+mn,hi);if(a>b-mn)a=b-mn;}
    else if(id==8){a=bound_view((value2-width)/2,lo,hi-width);b=a+width;}
    else if(id==15){const int32_t w=bound_view(value2/2,mn,hi-lo);a=bound_view((a+b-w)/2,lo,hi-w);b=a+w;}
    else return false;
    c.start_khz=uint32_t(a);c.stop_khz=uint32_t(b);return true;
}
inline bool range_field(unsigned id){return id==0||id==1||id==8||id==15;}
F10E_MATH_ATTR inline bool edit_quick_view(neptun_config::Channel& c,Markers& m,unsigned id,int d,uint32_t lo,uint32_t hi,uint32_t mn){
    if(id==17||id==18){
        if(!neptun_khz::adjust_marker(c,m,id,d))return false;
        m.screen[id-17]=255;return true;
    }
    if(!range_field(id)){
        if(!d||!neptun_config::valid_request(c))return false;
        if(d>32)d=32;else if(d< -32)d=-32;
        if(id==19||id==24){
            auto& level=id==19?m.level:m.level2;
            // Preserve old step-by-step behavior even for a persisted level
            // outside the current display depth (before keep_markers_visible).
            const int sign=d>0?1:-1;
            for(int n=d;n;n-=sign){const int v=int(level)+sign;if(v<=0&&v>=-int(c.depth))level=int8_t(v);}
        }else{
            if(id!=2&&id!=3&&id!=7&&id!=9)return false;
            // The permitted SDK editor already clamps each discrete control.
            for(int n=d;n;n+=d>0?-1:1)neptun_config::edit_controls(c,id,d>0?1:-1);
        }
        keep_markers_visible(c,m);return true;
    }
    const auto old=c;
    if(!set_view_value(c,id,quick_value(c,m,id)+2*d*int32_t(c.step_khz),lo,hi,mn))return false;
    if(old.start_khz==c.start_khz&&old.stop_khz==c.stop_khz)return false;
    neptun_khz::preserve_screen_markers(old,c,m);return true;
}
F10E_MATH_ATTR inline NumberResult edit_quick_number(neptun_config::Channel& c,Markers& m,unsigned id,int32_t value,uint32_t lo,uint32_t hi,uint32_t mn){
    if(!range_field(id)){
        const auto r=apply_quick_number<false>(c,m,id,value);
        if(r==NumberResult::Ok&&(id==17||id==18))m.screen[id-17]=255;
        return r;
    }
    if(value<0||uint32_t(value)>2u*neptun_config::max_khz)return NumberResult::Invalid;
    if(id!=8&&(value&1))return NumberResult::Grid;
    const auto old=c;
    if(!set_view_value(c,id,value,lo,hi,mn))return NumberResult::Invalid;
    neptun_khz::preserve_screen_markers(old,c,m);return NumberResult::Ok;
}
// Horizontal screen raster is wider than the original 205 data columns;
// keep the stored geometry, IPC extent and old CSV projection unchanged.
constexpr unsigned screen_width=230,grid_step=46;
constexpr bool vertical_grid(unsigned col){return col==41||col==82||col==123||col==164;}
inline unsigned screen_begin(unsigned col){return col*screen_width/neptun_khz::columns;}
inline unsigned data_column(unsigned x){return x<screen_width?((x+1u)*neptun_khz::columns-1u)/screen_width:255u;}
inline bool screen_read(const neptun_khz::Column* live,const SavedTrace* saved,unsigned x,neptun_khz::Peak& out){
    if(x>=neptun_khz::columns)return false;
    neptun_khz::Column c{};
    if(saved){if(!saved->valid||!neptun_khz::read_saved_column(saved,x,c))return false;}
    else if(!live||!neptun_khz::read_live_column(live,x,c))return false;
    if(!c.generation||c.level>80)return false;
    out={c,x};return true;
}
inline bool saved_peak(const SavedTrace& saved,neptun_khz::Peak& p){
    bool found=false;
    for(unsigned x=0;x<neptun_khz::columns;++x){neptun_khz::Peak q{};if(screen_read(nullptr,&saved,x,q)&&(!found||q.sample.level>p.sample.level)){p=q;found=true;}}
    return found;
}
inline bool same_view_acquisition(const neptun_config::Channel& a,const neptun_config::Channel& b){
    return a.start_khz==b.start_khz&&a.stop_khz==b.stop_khz&&neptun_config::same_acquisition(a,b);
}
// The current F17.6 SPECTRUM delegates RF calibration to n-RF-CAL.
// Preserve this lane's actual SET fields; no dormant local-CAL UI code.
F10E_MATH_ATTR inline bool edit_setup_value(neptun_config::Channel& c,neptun_cal::Reference& r,Markers& m,unsigned id,int d,bool select,int32_t n){
    if(id>=field_count||neptun_khz::quick_field(id)||id==14||(id>=11&&id<=13))return false;
    auto nc=c;auto nm=m;
    if(n>=0){if((id!=6&&id!=10)||uint32_t(n)%neptun_khz::keypad_scale)return false;
        const unsigned v=uint32_t(n)/neptun_khz::keypad_scale;
        if(id==6){if(v>8)return false;nc.average=uint8_t(v);}
        else{if(v!=256&&v!=512&&v!=1024&&v!=2048)return false;nc.fft_shift=v==256?0:v==512?1:v==1024?2:3;}
    }else{if(select)d=1;if(!d)return false;if(d>32)d=32;if(d< -32)d=-32;const int sign=d>0?1:-1;
        for(unsigned i=0;i<unsigned(d>0?d:-d);++i){if(marker_bit(id))nm.mode^=uint8_t(marker_bit(id));else neptun_config::edit_draft(nc,id,sign);if(!settings_valid(nc,r,nm))return false;}}
    if(!settings_valid(nc,r,nm))return false;
    keep_markers_visible(nc,nm);c=nc;m=nm;return true;
}
template<bool Legacy=true> __attribute__((noipa)) inline void make_record_path(char16_t* out,unsigned slot,unsigned kind){
    const char16_t* src=Legacy&&kind==1?u"/NEPTUN/NCK1_0.CFG":u"/NEPTUN/NSK1_0.CFG";
    constexpr unsigned length=19;__builtin_memcpy(out,src,length*sizeof(char16_t));out[length-6u]=slot?u'1':u'0';
}
inline bool rx_fault_message(const char* status){return status[0]=='R'&&status[1]=='X'&&status[2]==' ';}
inline unsigned plot_message_rows(const char*,const char*){return 0u;}
F10E_MATH_ATTR inline bool cache_line(char* cache,unsigned n,const char* data,unsigned len,bool changed){
    for(unsigned i=0;i<n;++i){const char c=i<len?data[i]:' ';if(!changed&&cache[i]!=c)changed=true;cache[i]=c;}return changed;
}
__attribute__((noipa)) inline void dirty_runs(ColumnRun& d,const ColumnRun& old,const ColumnRun& next){
    if(!old.same(next)){if(old.lo!=no_row)d.add(old.lo,old.hi);if(next.lo!=no_row)d.add(next.lo,next.hi);}
}
#if defined(NEPTUN_F10F_DIRTY_OUTLINE)
__attribute__((noipa))
#endif
inline ColumnRun dirty_rows(const ColumnRun& old,const ColumnRun& next,unsigned h,bool full,unsigned old_v,unsigned new_v,unsigned old_h,unsigned new_h,unsigned old_tick,unsigned new_tick){
    ColumnRun d;d.reset();if(full||old_v!=new_v){d.add(0,h-1);return d;}
    dirty_runs(d,old,next);
    if(old_h!=new_h){if(old_h<h)d.add(old_h,old_h);if(new_h<h)d.add(new_h,new_h);}
    if(old_tick!=new_tick){if(old_tick<h)d.add(old_tick,old_tick+5<h?old_tick+5:h-1);if(new_tick<h)d.add(new_tick,new_tick+5<h?new_tick+5:h-1);}return d;
}
inline void dirty_h2(ColumnRun& d,unsigned h,unsigned old_h,unsigned new_h){
    if(old_h!=new_h){if(old_h<h)d.add(old_h,old_h);if(new_h<h)d.add(new_h,new_h);}
}
enum PlotInk:unsigned { Background,GridInk,ReferenceInk,LiveInk,PeakInk,H1Ink,M2Ink,M1Ink,H2Ink };
template<class Pixel> __attribute__((noipa)) void fill_span(Pixel* out,const Pixel& value,unsigned lo,unsigned hi,const ColumnRun& dirty){if(lo<dirty.lo)lo=dirty.lo;if(hi>dirty.hi)hi=dirty.hi;for(unsigned y=lo;y<=hi;++y)out[y]=value;}
template<class Pixel> __attribute__((noipa)) void paint_column(Pixel* out,const Pixel* ink,const ColumnRun& dirty,const ColumnRun& live,const ColumnRun* ref,unsigned h,bool vgrid,unsigned vertical,unsigned horizontal,unsigned horizontal2,unsigned tick,bool archived=false,bool reference_top=false){
    if(dirty.lo==no_row||dirty.hi>=h)return;
    if(vertical){fill_span(out,ink[vertical==3?PeakInk:vertical==1?M1Ink:M2Ink],dirty.lo,dirty.hi,dirty);return;}
    fill_span(out,ink[vgrid?GridInk:Background],dirty.lo,dirty.hi,dirty);
    if(!vgrid)for(unsigned y=grid_step;y<h;y+=grid_step)fill_span(out,ink[GridInk],y,y,dirty);
    if(ref&&ref->lo!=no_row)fill_span(out,ink[ReferenceInk],ref->lo,ref->hi,dirty);
    if(live.lo!=no_row)fill_span(out,ink[archived?ReferenceInk:LiveInk],live.lo,live.hi,dirty);
    if(reference_top&&ref&&ref->lo!=no_row)fill_span(out,ink[ReferenceInk],ref->lo,ref->hi,dirty);
    if(tick!=no_row)fill_span(out,ink[PeakInk],tick,tick+5,dirty);
    if(horizontal2<h)fill_span(out,ink[H2Ink],horizontal2,horizontal2,dirty);
    if(horizontal<h)fill_span(out,ink[H1Ink],horizontal,horizontal,dirty);
}
// Compact display-only marker state: low bits vertical/grid/reference;
// h1/h2/tick in successive bytes. Exact live renderer, same pixel semantics.
__attribute__((noipa)) inline ColumnRun dirty_compact(const ColumnRun& old,const ColumnRun& next,unsigned h,bool full,uint32_t prior,uint32_t now){
    ColumnRun d;d.reset();if(full||((prior^now)&3u)){d.add(0,h-1);return d;}
    dirty_runs(d,old,next);
    for(unsigned shift=8;shift<=16;shift+=8){const unsigned a=(prior>>shift)&255u,b=(now>>shift)&255u;if(a!=b){if(a<h)d.add(a,a);if(b<h)d.add(b,b);}}
    const unsigned a=prior>>24,b=now>>24;
    if(a!=b){if(a<h)d.add(a,a+5<h?a+5:h-1);if(b<h)d.add(b,b+5<h?b+5:h-1);}
    return d;
}
template<class Pixel> __attribute__((noipa)) void paint_column_compact(Pixel* out,const Pixel* ink,const ColumnRun& dirty,const ColumnRun& live,const ColumnRun* ref,unsigned h,uint32_t flags){
    if(dirty.lo==no_row||dirty.hi>=h)return;
    const unsigned vertical=flags&3u;
    if(vertical==1u||vertical==3u){fill_span(out,ink[vertical==3u?PeakInk:M1Ink],dirty.lo,dirty.hi,dirty);return;}
    const bool vgrid=flags&4u,reference_top=flags&8u;
    fill_span(out,ink[vgrid?GridInk:Background],dirty.lo,dirty.hi,dirty);
    if(!vgrid)for(unsigned y=grid_step;y<h;y+=grid_step)fill_span(out,ink[GridInk],y,y,dirty);
    if(ref&&ref->lo!=no_row)fill_span(out,ink[ReferenceInk],ref->lo,ref->hi,dirty);
    if(live.lo!=no_row)fill_span(out,ink[LiveInk],live.lo,live.hi,dirty);
    if(reference_top&&ref&&ref->lo!=no_row)fill_span(out,ink[ReferenceInk],ref->lo,ref->hi,dirty);
    const unsigned tick=flags>>24,horizontal=(flags>>8)&255u,horizontal2=(flags>>16)&255u;
    if(tick!=no_row)fill_span(out,ink[PeakInk],tick,tick+5,dirty);
    if(horizontal2<h&&(flags&16u))fill_span(out,ink[H2Ink],horizontal2,horizontal2,dirty);
    if(horizontal<h)fill_span(out,ink[H1Ink],horizontal,horizontal,dirty);
    if(vertical==2u)for(unsigned y=dirty.lo;y<=dirty.hi;++y)if(!(y&4u))out[y]=ink[M2Ink];
}
template<class Line> inline void grouped_delta(Line& out,int32_t khz){
    Line digits;digits.s32(khz);unsigned i=khz<0?1u:0u;if(i)out.ch('-');
    for(;i<digits.len;++i){out.ch(digits.data[i]);const unsigned left=digits.len-i-1;if(left==6)out.ch('G');else if(left==3)out.ch('M');}out.str("kHz");
}
}
namespace neptun_export {
struct Line : neptun_khz::CsvLine {
    void str(const char* s){text(s);}
};
// Only the new RAW cache uses this schema; old test files are untouched.
struct CacheHeader {
    uint32_t words[12];
    __attribute__((noipa)) void set(const neptun_config::Channel& c,unsigned tiles){words[0]=0x3843534eu;words[1]=c.start_khz;words[2]=c.stop_khz;words[3]=neptun_config::sample_rate(c);words[4]=neptun_config::fft_size(c);words[5]=c.hann;words[6]=c.average;words[7]=c.lna;words[8]=c.vga;words[9]=c.amp;words[10]=tiles;words[11]=10000000u;}
    bool matches(const CacheHeader& h)const{for(unsigned i=0;i<12;++i)if(words[i]!=h.words[i])return false;return true;}
};
struct CacheTile {
    uint32_t index,seq,tick,digest;
    static __attribute__((noipa)) uint32_t hash(uint32_t index,uint32_t seq,uint32_t tick,const uint8_t* bins,unsigned n){uint32_t h=2166136261u;const uint32_t v[]={index,seq,tick,n};for(auto x:v)for(unsigned k=0;k<4;++k){h=(h^uint8_t(x))*16777619u;x>>=8;}for(unsigned k=0;k<n;++k)h=(h^bins[k])*16777619u;return h;}
    bool valid(unsigned i,const uint8_t* bins,unsigned n)const{return index==i&&seq&&digest==hash(index,seq,tick,bins,n);}
};
static_assert(sizeof(CacheHeader)==48&&sizeof(CacheTile)==16,"cache wire extent");
}
