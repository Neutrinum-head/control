// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <limits>
namespace neptun_core {
using Hz=int64_t;
struct FrequencyRange {
    Hz start{},stop{};
    Hz span() const{return stop-start;}
    // Twice the center is exact, including half-Hz centers.
    Hz center2() const{return start+stop;}
};
enum class EditResult { Ok, InvalidRange, OutsideDomain, HalfHzConflict };
enum class FrequencyField { Start, Stop, CenterTwice, Span };
inline bool valid_domain(Hz lo,Hz hi){
    return lo>=0&&hi>lo&&hi<=std::numeric_limits<Hz>::max()/2;
}
inline bool valid_range(const FrequencyRange& r,Hz lo,Hz hi){
    return valid_domain(lo,hi)&&r.start>=lo&&r.stop<=hi&&r.start<r.stop;
}
// Failed edits never mutate the active range. Center input uses twice-Hz.
// If the requested center/span parity cannot coexist with integer-Hz
// endpoints, report it explicitly rather than silently shifting frequency.
inline EditResult edit_range(FrequencyRange& r,FrequencyField field,Hz value,Hz lo,Hz hi){
    if(!valid_range(r,lo,hi))return EditResult::InvalidRange;
    FrequencyRange next=r;
    if(field==FrequencyField::Start||field==FrequencyField::Stop){
        if(value<lo||value>hi)return EditResult::OutsideDomain;
        if(field==FrequencyField::Start)next.start=value;
        else next.stop=value;
    }else if(field==FrequencyField::CenterTwice||field==FrequencyField::Span){
        const Hz width=field==FrequencyField::Span?value:r.span();
        const Hz mid2=field==FrequencyField::CenterTwice?value:r.center2();
        if(width<=0)return EditResult::InvalidRange;
        if(width>hi-lo||mid2<lo*2||mid2>hi*2)return EditResult::OutsideDomain;
        if((mid2&1)!=(width&1))return EditResult::HalfHzConflict;
        // Check before addition/subtraction, including arbitrary invalid inputs.
        if(mid2-lo*2<width||hi*2-mid2<width)return EditResult::OutsideDomain;
        next.start=(mid2-width)/2;
        next.stop=(mid2+width)/2;
    }else return EditResult::InvalidRange;
    if(!valid_range(next,lo,hi))return EditResult::InvalidRange;
    r=next;return EditResult::Ok;
}
}
