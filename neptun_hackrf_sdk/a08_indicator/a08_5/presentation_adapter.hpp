// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Producer-side projection of reference laboratory snapshots.
// Consumer reads compact values; no IPC, RF or audio hardware access.
#include "../a08_4/channel_state.hpp"
#include "../a08_4c_f1/compact_numeric.hpp"
namespace neptun_indicator::screen {
namespace c=neptun_indicator::channel;
namespace p=neptun_indicator::presentation;
namespace n=neptun_indicator::numeric;
enum class Unit:uint8_t { Dbfs, RelativeDb };
enum Extra:uint8_t { BackgroundReady=1, ReferenceFrozen=2, ComparisonValid=4, Outside=8, ToneValid=16, Continuous=32 };
struct ViewRecord {
    p::Record record{};
    p::Db10 comparison{p::unavailable};
    uint16_t tone_hz{};
    c::Quality quality{c::Quality::Unconfigured};
    Unit primary_unit{Unit::Dbfs};
    uint8_t extra{};
};
inline ViewRecord adapt(const c::Snapshot& s,p::Identity id,c::Mode mode){
    ViewRecord v{};
    v.record.identity=id;
    v.quality=s.quality;
    v.primary_unit=mode==c::Mode::Auto?Unit::RelativeDb:Unit::Dbfs;
    if(s.sequence!=id.sequence||s.end_us!=id.end_us||
       (s.quality==c::Quality::Fresh&&(!id.profile||!id.channel||!id.epoch||!id.sequence))){
        v.quality=c::Quality::Invalid;return v;
    }
    if(s.background_ready)v.extra|=BackgroundReady;
    if(s.guard_frozen)v.extra|=ReferenceFrozen;
    if(s.quality!=c::Quality::Fresh)return v;
    p::Values values{true,{s.display_avg.valid,s.display_avg.db},{s.act.valid,s.act.db},
        {s.avg.valid,s.avg.db},{s.avg_bar.valid,s.avg_bar.lit},{s.act_bar.valid,s.act_bar.lit}};
    v.record=p::project(id,values);
    if(s.continuous)v.extra|=Continuous;
    if(s.comparison.valid){
        v.comparison=p::decimal_db(true,s.comparison.delta_db);
        if(v.comparison!=p::unavailable){
            v.extra|=ComparisonValid;
            if(s.comparison.outside)v.extra|=Outside;
        }
    }
    if(s.level_tone.audible&&std::isfinite(s.level_tone.hz)&&s.level_tone.hz>=1.0&&s.level_tone.hz<=65535.0){
        v.tone_hz=uint16_t(std::round(s.level_tone.hz));v.extra|=ToneValid;
    }
    return v;
}
struct Readout {n::Text primary{},secondary{};uint32_t primary_count{},secondary_count{};};
inline Readout readout(const ViewRecord& v){
    if(v.quality!=c::Quality::Fresh||!(v.record.row.flags&p::Fresh))
        return {n::format(p::unavailable),n::format(p::unavailable),0,0};
    const auto& r=v.record.row;
    return {n::format(r.primary),n::format(r.secondary),
        (r.flags&p::PrimaryBar)?r.primary_count:0u,
        (r.flags&p::SecondaryBar)?r.secondary_count:0u};
}
} // namespace neptun_indicator::screen
