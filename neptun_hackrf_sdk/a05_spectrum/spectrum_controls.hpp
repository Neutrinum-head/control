// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_a05 {
// Field identities are shared with existing A05 editor; display order is independent.
constexpr unsigned field_count=22,quick_count=10,setup_count=12;
constexpr bool quick_field(unsigned id){
    return id<=3||id==7||id==8||id==9||id==15||id==17||id==18;
}
constexpr unsigned setup_field(unsigned ordinal){
    for(unsigned id=0;id<field_count;++id)
        if(!quick_field(id)){if(!ordinal)return id;--ordinal;}
    return field_count;
}
constexpr unsigned quick_field_at(unsigned ordinal){
    // START, STOP, CENTER, SPAN, STEP, LNA, VGA, SCALE, M1, M2.
    return ordinal==0?0:ordinal==1?1:ordinal==2?8:ordinal==3?15:
           ordinal==4?9:ordinal==5?2:ordinal==6?3:ordinal==7?7:
           ordinal==8?17:ordinal==9?18:field_count;
}
struct Markers {
    int64_t a_hz,b_hz;
    int8_t level;
    uint8_t mode;
    __attribute__((always_inline)) Markers(){volatile Markers* self=this;self->a_hz=99000000;self->b_hz=100000000;self->level=-40;self->mode=0;}
};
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
}
