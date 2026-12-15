// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#ifndef F10E_MATH_ATTR

#if defined(NEPTUN_F10E_IPA_MATH)
#define F10E_MATH_ATTR __attribute__((noinline,noclone))
#else
#define F10E_MATH_ATTR __attribute__((noipa))
#endif
#endif
namespace neptun_a05 {
// Field identities are shared with existing A05 editor; display order is independent.
constexpr unsigned field_count=25,quick_count=12,setup_count=10;
constexpr bool quick_field(unsigned id){
    return id<=3||id==7||id==8||id==9||id==15||id==17||id==18||id==19||id==24;
}
constexpr unsigned setup_field(unsigned ordinal){
    for(unsigned id=0;id<field_count;++id)
        if(id<20&&!quick_field(id)){if(!ordinal)return id;--ordinal;}
    return field_count;
}
// One 12-byte field map; no address/pointer relocations.
static constexpr uint8_t quick_fields[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.quick_fields"),used))={0,1,8,15,9,2,3,7,17,18,19,24};
static_assert(sizeof quick_fields==quick_count);
constexpr unsigned quick_field_at(unsigned ordinal){
    return ordinal<quick_count?quick_fields[ordinal]:field_count;
}
// Main controls use two columns: two rows above and three below the graph.
constexpr unsigned quick_hit(int x,int y){
    return x<0||x>=232||y<0?12u:y<32?unsigned(y/16*2+x/116):
           y>=212&&y<276?unsigned(4+(y-212)/16*2+x/116):12u;
}
static constexpr char quick_labels[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.quick_labels"),used))=
    "Start:\0" "End:\0" "Move:\0" "Span:\0" "Step:\0" "LNA:\0" "VGA:\0" "Scale:\0" "M1:\0" "M2:\0" "H1:-\0" "H2:-\0";
static constexpr uint8_t quick_offsets[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.quick_offsets"),used))={0,7,12,18,24,30,35,40,47,51,55,60};
static_assert(sizeof quick_offsets==quick_count&&sizeof quick_labels<=256);
inline const char* quick_label(unsigned ordinal){
    return quick_labels+quick_offsets[ordinal<quick_count?ordinal:quick_count-1];
}
struct Markers {
    int64_t a_hz,b_hz;
    int8_t level,level2;
    uint8_t mode;
    __attribute__((noipa)) Markers(){volatile Markers* self=this;self->a_hz=99000000;self->b_hz=100000000;self->level=-40;self->level2=-60;self->mode=1;}
};
// Requested cursors are constrained to the half-open visible interval.
// Preserve an in-band request; re-home out-of-band cursors independently.
F10E_MATH_ATTR inline bool marker_in_range(const neptun_config::Channel& c,int64_t hz){
    return hz>=neptun_mk::khz_hz(c.start_khz)&&hz<neptun_mk::khz_hz(c.stop_khz);
}
F10E_MATH_ATTR inline void keep_markers_visible(const neptun_config::Channel& c,Markers& m){
    if(c.stop_khz<=c.start_khz)return;
    const int64_t lo=neptun_mk::khz_hz(c.start_khz);
    const int64_t hi=neptun_mk::khz_hz(c.stop_khz);
    const uint32_t width=c.stop_khz-c.start_khz,q=width/3u,r=width-q*3u;
    const int64_t third=neptun_mk::khz_hz(q)+(r*1000u)/3u;
    if(m.a_hz<lo||m.a_hz>=hi)m.a_hz=lo+third;
    if(m.b_hz<lo||m.b_hz>=hi)m.b_hz=lo+third+third+unsigned(r==2u);
    if(m.level< -int(c.depth))m.level=-int(c.depth);
    if(m.level2< -int(c.depth))m.level2=-int(c.depth);
}
// H mode uses the right-hand lower marker slot for the level control.
inline unsigned visible_quick_field(unsigned ordinal,const Markers&){return quick_field_at(ordinal);}
constexpr unsigned marker_bit(unsigned id){return id==16?1u:id>=20&&id<=23?2u<<(id-20):0u;}
constexpr unsigned settings_rows(bool cal){return cal?4u:10u;}
constexpr unsigned settings_row(bool cal,unsigned i){
    if(i>=settings_rows(cal))return field_count;
    if(cal)return 11u+i;
    return i==0?4u:i==1?5u:i==2?6u:i==3?10u:i==4?14u:i==5?16u:20u+i-6u;
}
enum class NumberResult { Ok, Grid, Invalid };
// Exact 0..7.1 GHz Hz->kHz conversion with bounded 32-bit division.
// 4 GHz is divisible by 1000; no rounding and no 64-bit divide/modulo.
inline bool exact_khz(int64_t hz,uint32_t& khz){
    if(hz<0||hz>int64_t(neptun_config::max_khz)*1000)return false;
    const bool upper=hz>=4000000000LL;
    const uint32_t low=uint32_t(upper?hz-4000000000LL:hz);
    if(low%1000u)return false;
    khz=low/1000u+(upper?4000000u:0u);return true;
}
// Explicit adapter: accepted F7-F3 Channel/Reference/CSV are kHz-based.
// No rounding. Start/stop drafts may be edited independently.
__attribute__((noipa)) inline NumberResult apply_number(neptun_config::Channel& c,uint32_t& ref,Markers& markers,unsigned field,int64_t hz){
    constexpr int64_t max_hz=int64_t(neptun_config::max_khz)*1000;
    if(hz<0||hz>max_hz)return NumberResult::Invalid;
    if(field==17||field==18){(field==17?markers.a_hz:markers.b_hz)=hz;return NumberResult::Ok;}
    if(field==0||field==1||field==12){
        uint32_t khz=0;
        if(!exact_khz(hz,khz))return NumberResult::Grid;
        if(field==0)c.start_khz=khz;
        else if(field==1)c.stop_khz=khz;
        else ref=khz;
        return NumberResult::Ok;
    }
    if(field!=8&&field!=15)return NumberResult::Invalid;
    if(c.stop_khz<=c.start_khz||c.stop_khz>neptun_config::max_khz)return NumberResult::Invalid;
    const bool center=field==8;
    if(!center&&!hz)return NumberResult::Invalid;
    if(!center&&(hz&1))return NumberResult::Grid;
    const int64_t half=center?int64_t(c.stop_khz-c.start_khz)*500:hz/2;
    const int64_t middle=center?hz:neptun_config::center(c);
    if(middle<half||middle+half>max_hz)return NumberResult::Invalid;
    uint32_t lo=0,hi=0;
    if(!exact_khz(middle-half,lo)||!exact_khz(middle+half,hi))return NumberResult::Grid;
    c.start_khz=lo;c.stop_khz=hi;
    return NumberResult::Ok;
}
// Import one existing JSON band atomically; no silent Hz-to-kHz rounding.
inline NumberResult apply_profile_range(neptun_config::Channel& c,uint64_t start,uint64_t stop){
    constexpr uint64_t max_hz=uint64_t(neptun_config::max_khz)*1000u;
    if(start>=stop||stop>max_hz)return NumberResult::Invalid;
    auto next=c;uint32_t unused_ref=0;Markers unused_markers{};
    auto result=apply_number(next,unused_ref,unused_markers,0,int64_t(start));
    if(result!=NumberResult::Ok)return result;
    result=apply_number(next,unused_ref,unused_markers,1,int64_t(stop));
    if(result!=NumberResult::Ok)return result;
    if(!neptun_config::valid_request(next))return NumberResult::Invalid;
    c=next;return NumberResult::Ok;
}
// The keypad's decimal representation is MHz for frequencies and a plain
// integer dB for gain/scale. In both cases KeypadEntry returns units * 1e6.
F10E_MATH_ATTR inline int64_t quick_value(const neptun_config::Channel& c,const Markers& m,unsigned id){
    if(id==0)return neptun_mk::khz_hz(c.start_khz);
    if(id==1)return neptun_mk::khz_hz(c.stop_khz);
    if(id==8)return neptun_config::center(c);
    if(id==15)return neptun_mk::khz_hz(c.stop_khz-c.start_khz);
    if(id==9)return neptun_mk::khz_hz(c.step_khz);
    if(id==17)return m.a_hz;
    if(id==18)return m.b_hz;
    // All gain/level operands are bytes: signed product fits int32_t.
    const int magnitude=id==19||id==24?-int(id==19?m.level:m.level2):
        int(id==2?c.lna:id==3?c.vga:c.depth);
    return int32_t(magnitude)*1000000;
}
inline bool quick_db(unsigned id){return id==2||id==3||id==7;}
__attribute__((noipa)) inline NumberResult apply_quick_number(neptun_config::Channel& c,Markers& m,unsigned id,int64_t value){
    if(id>=field_count||!quick_field(id)||value<0)return NumberResult::Invalid;
    auto next=c;auto mark=m;uint32_t unused=0;
    if(id==19||id==24){
        if(value>int64_t(c.depth)*1000000||uint32_t(value)%1000000u)return NumberResult::Invalid;
        (id==19?mark.level:mark.level2)=-int(uint32_t(value)/1000000u);
    }else if(quick_db(id)){
        if(value>80000000||uint32_t(value)%1000000u)return NumberResult::Invalid;
        const auto v=uint8_t(uint32_t(value)/1000000u);
        if(id==2)next.lna=v;else if(id==3)next.vga=v;else next.depth=v;
    }else if(id==9){
        if(value>1000000000)return NumberResult::Invalid;
        if(uint32_t(value)%1000u)return NumberResult::Grid;
        next.step_khz=uint32_t(value)/1000u;
    }else{
        const auto r=apply_number(next,unused,mark,id,value);
        if(r!=NumberResult::Ok)return r;
    }
    if(!neptun_config::valid_request(next))return NumberResult::Invalid;
    if((id==17&&!marker_in_range(next,mark.a_hz))||(id==18&&!marker_in_range(next,mark.b_hz)))return NumberResult::Invalid;
    keep_markers_visible(next,mark);
    c=next;m=mark;return NumberResult::Ok;
}
// Span changes by one step. Odd-kHz widths use the nearest representable
// symmetric interval (center displacement at most 0.5 kHz per operation).
F10E_MATH_ATTR inline bool span_step(neptun_config::Channel& c,int sign){
    // Valid channel endpoints and +/-1 step fit signed 32-bit kHz.
    if(!neptun_config::valid_request(c)||(sign!=1&&sign!=-1))return false;
    const int32_t span=int32_t(c.stop_khz)-int32_t(c.start_khz);
    const int32_t width=span+sign*int32_t(c.step_khz);
    if(width<int32_t(neptun_config::min_span)||width>int32_t(neptun_config::max_request_span))return false;
    const int32_t twice=int32_t(c.start_khz+c.stop_khz);
    int32_t lo=(twice-width+(twice&1))/2;
    if(lo<0)lo=0;
    if(lo+width>int32_t(neptun_config::max_khz))lo=int32_t(neptun_config::max_khz)-width;
    auto next=c;next.start_khz=uint32_t(lo);next.stop_khz=uint32_t(lo+width);
    if(!neptun_config::valid_request(next))return false;
    c=next;return true;
}
// Bounded encoder geometry. Width is preserved while panning; zoom shifts
// the center only as needed to fit the original capture or RF domain.
inline int32_t bound_view(int32_t v,int32_t lo,int32_t hi){return v<lo?lo:v>hi?hi:v;}
F10E_MATH_ATTR inline bool adjust_view(neptun_config::Channel& c,unsigned id,int delta,uint32_t low,uint32_t high,uint32_t minimum,bool coarse=false){
    if(high<=low||high>neptun_config::max_khz||!minimum)return false;
    const int32_t lo=int32_t(low),hi=int32_t(high),available=hi-lo;
    const int32_t smallest=minimum>uint32_t(available)?available:int32_t(minimum);
    const int32_t width=bound_view(int32_t(c.stop_khz-c.start_khz),smallest,available);
    int32_t a=bound_view(int32_t(c.start_khz),lo,hi-width),b=a+width;
    const int32_t change=delta*int32_t(c.step_khz);
    if(id==0)a=bound_view(a+change,lo,b-smallest);
    else if(id==1)b=bound_view(b+change,a+smallest,hi);
    else if(id==8){a=bound_view(a+change,lo,hi-width);b=a+width;}
    else if(id==15){
        int32_t w=bound_view(width+change,smallest,available);
        if(coarse){
            w=width;const int32_t step=int32_t(c.step_khz);
            for(unsigned i=0;i<unsigned(delta>0?delta:-delta);++i){
                const int32_t next=bound_view(w>2*step?(delta>0?w*2:w/2):w+(delta>0?step:-step),smallest,available);
                if(next==w)break;
                w=next;
            }
        }
        const int32_t twice=a+b;
        a=bound_view((twice-w+(twice&1))/2,lo,hi-w);b=a+w;
    }else return false;
    if(c.start_khz==uint32_t(a)&&c.stop_khz==uint32_t(b))return false;
    c.start_khz=uint32_t(a);c.stop_khz=uint32_t(b);return true;
}
F10E_MATH_ATTR inline bool adjust_quick(neptun_config::Channel& c,Markers& m,unsigned id,int delta,
    uint32_t lo=0,uint32_t hi=neptun_config::max_khz,uint32_t minimum=neptun_config::min_span,bool coarse=false){
    if(id>=field_count||!quick_field(id)||!neptun_config::valid_request(c)||!delta)return false;
    if(delta>32)delta=32;else if(delta< -32)delta=-32;
    if(id==0||id==1||id==8||id==15){
        if(!adjust_view(c,id,delta,lo,hi,minimum,coarse))return false;
        keep_markers_visible(c,m);return true;
    }
    const int sign=delta>0?1:-1;
    auto next=c;auto mark=m;
    for(unsigned n=0;n<unsigned(delta>0?delta:-delta);++n){
        if(id==19||id==24){
            auto& level=id==19?mark.level:mark.level2;
            const int v=int(level)+sign;
            if(v<=0&&v>=-int(next.depth))level=int8_t(v);
        }else if(id==17||id==18){
            // A coarse step crossing a plot edge lands on the last legal Hz.
            // Range changes still re-home out-of-band markers independently.
            const int64_t step=neptun_mk::khz_hz(next.step_khz);
            auto value=(id==17?mark.a_hz:mark.b_hz)+(sign>0?step:-step);
            const int64_t lo=neptun_mk::khz_hz(next.start_khz),hi=neptun_mk::khz_hz(next.stop_khz)-1;
            (id==17?mark.a_hz:mark.b_hz)=value<lo?lo:value>hi?hi:value;
        }else{
            auto candidate=next;neptun_config::edit_draft(candidate,id,sign);
            if(!neptun_config::valid_request(candidate))break;
            next=candidate;
        }
    }
    keep_markers_visible(next,mark);
    c=next;m=mark;return true;
}
}
