// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "f12_time_scope.hpp"
// Presentation-only projection of a private, already validated Snapshot.
// No RF/IPC/clock ownership, no signal processing, no retained snapshot.
// Caller passes nullptr if current generation is absent or invalidated.
namespace neptun::f12::display {
struct TimingView {
    uint64_t width_ns=0, period_ns=0;
    uint32_t rate_millihz=0;
    bool width_available=false, repetition_available=false;
};
inline uint64_t rounded_ratio(uint64_t numerator,uint64_t denominator){
    // All callers below have positive denominator and proved bounded numerator.
    return (numerator+denominator/2u)/denominator;
}
inline TimingView timing(const Snapshot* s){
    TimingView out{};
    // Current F12 contract is exactly 4 MS/s, i.e. 250 ns/sample.
    // Do not silently apply this conversion to a different future clock.
    if(!s||!s->context.valid()||s->context.fs!=4000000u||!s->count||
       s->count>max_block||s->bins!=(s->count<scope_bins?s->count:scope_bins))return out;
    const auto& t=s->timing;
    if(t.saturated||!t.widths||t.width_sum<t.widths||
       t.width_sum>uint64_t(t.widths)*UINT32_MAX||t.periods!=t.widths-1u)return out;
    // Bound: UINT32_MAX*UINT16_MAX*250 < 2^57.
    out.width_ns=rounded_ratio(t.width_sum*250u,t.widths);
    out.width_available=true;
    // One complete pulse yields width only. Repetition is a separate valid field.
    if(!t.periods||!t.period_min||t.period_max<t.period_min||
       t.period_sum<uint64_t(t.periods)*t.period_min||
       t.period_sum>uint64_t(t.periods)*t.period_max||
       !t.period_valid(s->context.period_spread_pct))return out;
    // Mean frequency = reciprocal of mean period; do not average 1/T.
    // Bound: 4e9*UINT16_MAX < 2^48; frequency <= 4e9 mHz.
    out.period_ns=rounded_ratio(t.period_sum*250u,t.periods);
    out.rate_millihz=uint32_t(rounded_ratio(uint64_t(4000000000u)*t.periods,t.period_sum));
    out.repetition_available=true;
    return out;
}
} // namespace neptun::f12::display
