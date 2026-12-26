// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_a05 {
// Field identities are shared with existing A05 editor; display order is independent.
constexpr unsigned field_count=22,quick_count=10,setup_count=10;
constexpr bool quick_field(unsigned id){
    return id<=3||id==7||id==8||id==9||id==15||id==17||id==18;
}
constexpr unsigned setup_field(unsigned ordinal){
    for(unsigned id=0;id<field_count;++id)
        if(id<20&&!quick_field(id)){if(!ordinal)return id;--ordinal;}
    return field_count;
}
constexpr unsigned quick_field_at(unsigned ordinal){
    // START, STOP, CENTER, SPAN, STEP, LNA, VGA, SCALE, M1, M2.
    return ordinal==0?0:ordinal==1?1:ordinal==2?8:ordinal==3?15:
           ordinal==4?9:ordinal==5?2:ordinal==6?3:ordinal==7?7:
           ordinal==8?17:ordinal==9?18:field_count;
}
// Main controls use two columns: two rows above and three below the graph.
constexpr unsigned quick_hit(int x,int y){
    return x<0||x>=232||y<0?10u:y<32?unsigned(y/16*2+x/116):
           y>=228&&y<276?unsigned(4+(y-228)/16*2+x/116):10u;
}
inline const char* quick_label(unsigned ordinal){
    return ordinal==0?"Start:":ordinal==1?"End:":ordinal==2?"Move:":ordinal==3?"Span:":
           ordinal==4?"Step:":ordinal==5?"LNA:":ordinal==6?"VGA:":ordinal==7?"Scale:":ordinal==8?"M1:":"M2:";
}
struct Markers {
    int64_t a_hz,b_hz;
    int8_t level;
    uint8_t mode;
    __attribute__((always_inline)) Markers(){volatile Markers* self=this;self->a_hz=99000000;self->b_hz=100000000;self->level=-40;self->mode=0;}
};
// Requested cursors are constrained to the half-open visible interval.
// Preserve an in-band request; re-home out-of-band cursors independently.
inline bool marker_in_range(const neptun_config::Channel& c,int64_t hz){
    return hz>=int64_t(c.start_khz)*1000&&hz<int64_t(c.stop_khz)*1000;
}
inline void keep_markers_visible(const neptun_config::Channel& c,Markers& m){
    if(c.stop_khz<=c.start_khz)return;
    const int64_t lo=int64_t(c.start_khz)*1000,span=int64_t(c.stop_khz-c.start_khz)*1000;
    if(!marker_in_range(c,m.a_hz))m.a_hz=lo+span/3;
    if(!marker_in_range(c,m.b_hz))m.b_hz=lo+2*span/3;
    if(m.mode==3&&m.level< -int(c.depth))m.level=-int(c.depth);
}
// H mode uses the right-hand lower marker slot for the level control.
inline unsigned visible_quick_field(unsigned ordinal,const Markers& m){
    return ordinal==9&&m.mode==3?19u:quick_field_at(ordinal);
}
constexpr unsigned settings_rows(bool cal){return cal?4u:6u;}
constexpr unsigned settings_row(bool cal,unsigned i){
    if(i>=settings_rows(cal))return field_count;
    if(cal)return 11u+i;
    return i==0?4u:i==1?5u:i==2?6u:i==3?10u:i==4?14u:16u;
}
enum class NumberResult { Ok, Grid, Invalid };
// Explicit adapter: accepted F7-F3 Channel/Reference/CSV are kHz-based.
// No rounding. Start/stop drafts may be edited independently.
inline NumberResult apply_number(neptun_config::Channel& c,uint32_t& ref,Markers& markers,unsigned field,int64_t hz){
    constexpr int64_t max_hz=int64_t(neptun_config::max_khz)*1000;
    if(hz<0||hz>max_hz)return NumberResult::Invalid;
    if(field==17||field==18){(field==17?markers.a_hz:markers.b_hz)=hz;return NumberResult::Ok;}
    if(field==0||field==1||field==12){
        if(hz%1000)return NumberResult::Grid;
        const uint32_t khz=uint32_t(hz/1000);
        if(field==0)c.start_khz=khz;
        else if(field==1)c.stop_khz=khz;
        else ref=khz;
        return NumberResult::Ok;
    }
    if(field!=8&&field!=15)return NumberResult::Invalid;
    neptun_core::FrequencyRange range{int64_t(c.start_khz)*1000,int64_t(c.stop_khz)*1000};
    const auto result=neptun_core::edit_range(range,field==8?neptun_core::FrequencyField::CenterTwice:neptun_core::FrequencyField::Span,field==8?hz*2:hz,0,max_hz);
    if(result==neptun_core::EditResult::HalfHzConflict)return NumberResult::Grid;
    if(result!=neptun_core::EditResult::Ok)return NumberResult::Invalid;
    if(range.start%1000||range.stop%1000)return NumberResult::Grid;
    c.start_khz=uint32_t(range.start/1000);c.stop_khz=uint32_t(range.stop/1000);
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
inline int64_t quick_value(const neptun_config::Channel& c,const Markers& m,unsigned id){
    if(id==0)return int64_t(c.start_khz)*1000;
    if(id==1)return int64_t(c.stop_khz)*1000;
    if(id==8)return neptun_config::center(c);
    if(id==15)return int64_t(c.stop_khz-c.start_khz)*1000;
    if(id==9)return int64_t(c.step_khz)*1000;
    if(id==17)return m.a_hz;
    if(id==18)return m.b_hz;
    if(id==19)return int64_t(-int(m.level))*1000000;
    return int64_t(id==2?c.lna:id==3?c.vga:c.depth)*1000000;
}
inline bool quick_db(unsigned id){return id==2||id==3||id==7;}
inline NumberResult apply_quick_number(neptun_config::Channel& c,Markers& m,unsigned id,int64_t value){
    if(id>=field_count||(!quick_field(id)&&!(id==19&&m.mode==3))||value<0)return NumberResult::Invalid;
    auto next=c;auto mark=m;uint32_t unused=0;
    if(id==19){
        if(value>int64_t(c.depth)*1000000||value%1000000)return NumberResult::Invalid;
        mark.level=-int(value/1000000);
    }else if(quick_db(id)){
        if(value>80000000||value%1000000)return NumberResult::Invalid;
        const auto v=uint8_t(value/1000000);
        if(id==2)next.lna=v;else if(id==3)next.vga=v;else next.depth=v;
    }else if(id==9){
        if(value>1000000000)return NumberResult::Invalid;
        if(value%1000)return NumberResult::Grid;
        next.step_khz=uint32_t(value/1000);
    }else{
        const auto r=apply_number(next,unused,mark,id,value);
        if(r!=NumberResult::Ok)return r;
    }
    if(!neptun_config::valid_request(next))return NumberResult::Invalid;
    if((id==17&&!marker_in_range(next,mark.a_hz))||(id==18&&!marker_in_range(next,mark.b_hz)))return NumberResult::Invalid;
    keep_markers_visible(next,mark);
    c=next;m=mark;return NumberResult::Ok;
}
// Apply bounded encoder deltas to a temporary copy. Span changes move both
// edges by one step, preserving the exact center even on an odd-kHz grid.
inline bool adjust_quick(neptun_config::Channel& c,Markers& m,unsigned id,int delta){
    if(id>=field_count||(!quick_field(id)&&!(id==19&&m.mode==3))||!neptun_config::valid_request(c)||!delta)return false;
    if(delta>32)delta=32;else if(delta< -32)delta=-32;
    const int sign=delta>0?1:-1;
    auto next=c;auto mark=m;
    for(unsigned n=0;n<unsigned(delta>0?delta:-delta);++n){
        if(id==19){
            const int v=int(mark.level)+sign;
            if(v<=0&&v>=-int(next.depth))mark.level=int8_t(v);
        }else if(id==15||id==17||id==18){
            const auto value=quick_value(next,mark,id)+int64_t(sign)*next.step_khz*(id==15?2000:1000);
            if(apply_quick_number(next,mark,id,value)!=NumberResult::Ok)break;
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
