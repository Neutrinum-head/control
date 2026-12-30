// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ipc_transaction.hpp"
#include "../a08_5/presentation_adapter.hpp"
#include "channel_readout.hpp"
namespace neptun_indicator::ipc_display {
namespace wire=neptun_ipc;
namespace screen=neptun_indicator::screen;
namespace pv=neptun_indicator::presentation;
namespace cr=neptun_indicator::channel_readout;
enum class Outcome:uint8_t { Unavailable, Invalid, Partial, Ready };
struct Received {
    screen::ViewRecord view{};
    uint64_t remote_ticks{};
    uint32_t remote_rate{};
};
// GCC 9.2.1 can emit anonymous aggregate initialization data outside the
// external application's region. Keep the exact reset value in the app's
// existing section namespace, using the same source-local pattern as ViewRecord.
#if defined(__ARM_ARCH_6M__)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.empty_received"),used))
static const Received empty_received_value{};
static __attribute__((noipa)) const Received& empty_received(){return empty_received_value;}
#else
inline const Received& empty_received(){static const Received value{};return value;}
#endif
// A common-clock conversion is supplied by the eventual qualified controller.
// Never derive measurement age by subtracting unrelated clock domains.
struct Timing { bool qualified{}; uint64_t end_us{}; };
namespace detail {
// Internal consumer of a local result. CoreChecked=true is reserved for
// Controller::collect after the pinned IndicatorClient has successfully
// unpacked and checked the Complete payload. No transport check is skipped.
// Keep independent app identity, freshness, sentinel, unit and UI checks.
// Failed projection leaves out unchanged; both public consumers invalidate.
template<bool CoreChecked>
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline Outcome map_payload(wire::Status status,const wire::IndicatorResult& r,
    uint64_t profile,uint64_t channel,uint64_t epoch,uint64_t previous_sequence,
    const Timing& timing,cr::Record& out){
    if(status!=wire::Status::Complete)return Outcome::Unavailable;
    if constexpr(!CoreChecked)if(!wire::result_valid(r))return Outcome::Invalid;
    const uint32_t mask=r.valid_mask;
    if(!profile||!channel||!epoch||r.profile!=profile||
       r.channel!=channel||r.sequence<=previous_sequence||!timing.qualified||
       (r.unit!=1&&r.unit!=3)||((mask&16u)&&r.primary_count>60u)||
       ((mask&32u)&&r.secondary_count>60u))return Outcome::Invalid;
    if(r.quality!=1)return Outcome::Partial;
    if(((mask&1u)&&!pv::finite(r.primary_db10))||
       ((mask&2u)&&!pv::finite(r.secondary_db10))||
       ((mask&4u)&&!pv::finite(r.absolute_db10))||
       ((mask&8u)&&!pv::finite(r.comparison_db10))||
       ((mask&16u)&&!(mask&1u))||((mask&32u)&&!(mask&2u))||
       ((mask&64u)&&!r.tone_hz))return Outcome::Invalid;
    // Complete named-field assignment: no temporary level array, reset
    // record copy or repeated flag read-modify-write on successful projection.
    static_assert(pv::PrimaryBar==1&&pv::SecondaryBar==2&&pv::Fresh==4&&
                  screen::ComparisonValid==4&&screen::ToneValid==16,"wire projection flags");
    out.end_us=timing.end_us;
    out.quality_code=uint8_t(screen::c::Quality::Fresh);
    out.primary_unit=r.unit==1?screen::Unit::Dbfs:screen::Unit::RelativeDb;
    auto& row=out.row;
    row.primary=mask&1u?r.primary_db10:pv::unavailable;
    row.secondary=mask&2u?r.secondary_db10:pv::unavailable;
    row.absolute=mask&4u?r.absolute_db10:pv::unavailable;
    out.comparison=mask&8u?r.comparison_db10:pv::unavailable;
    row.primary_count=mask&16u?r.primary_count:0;
    row.secondary_count=mask&32u?r.secondary_count:0;
    out.tone_hz=mask&64u?r.tone_hz:0;
    row.flags=uint8_t(pv::Fresh|((mask>>4)&3u));
    out.extra=uint8_t(((mask&8u)>>1)|((mask&64u)>>2));
    return Outcome::Ready;
}
} // namespace detail
#if defined(NEPTUN_A09_CHECKED_IPC)
inline Outcome map_compact(bool transaction_ok,wire::Status status,const wire::IndicatorResult& r,
    uint64_t profile,uint64_t channel,uint64_t epoch,uint64_t previous_sequence,
    Timing timing,cr::Record& out){
    const auto result=transaction_ok?detail::map_payload<false>(status,r,profile,channel,epoch,previous_sequence,timing,out):Outcome::Unavailable;
    if(result!=Outcome::Ready)out=cr::empty();
    return result;
}
#else
#if defined(__ARM_ARCH_6M__)
#if defined(NEPTUN_D16_LOCAL) && !defined(NEPTUN_RF_CAL_ROLE)
__attribute__((optimize("no-split-wide-types")))
#endif
__attribute__((noipa))
#endif
inline Outcome map_compact(bool transaction_ok,wire::Status status,const wire::IndicatorResult& r,
    uint64_t profile,uint64_t channel,uint64_t epoch,uint64_t previous_sequence,
    Timing timing,cr::Record& out){
    out=cr::empty();
    if(!transaction_ok||status!=wire::Status::Complete)return Outcome::Unavailable;
    if(!profile||!channel||!epoch||!wire::result_valid(r)||r.profile!=profile||
       r.channel!=channel||r.sequence<=previous_sequence||!timing.qualified||
       (r.unit!=1&&r.unit!=3)||((r.valid_mask&16u)&&r.primary_count>60u)||
       ((r.valid_mask&32u)&&r.secondary_count>60u))return Outcome::Invalid;
    if(r.quality!=1)return Outcome::Partial;
    // CORE's current signed dB10 contract does not define special sentinel
    // values. Do not interpret them as zero-power or overflow implicitly.
    const int16_t levels[]={r.primary_db10,r.secondary_db10,r.absolute_db10,r.comparison_db10};
    for(unsigned i=0;i<4;++i)if((r.valid_mask&(1u<<i))&&!pv::finite(levels[i]))return Outcome::Invalid;
    if(((r.valid_mask&16u)&&!(r.valid_mask&1u))||
       ((r.valid_mask&32u)&&!(r.valid_mask&2u))||
       ((r.valid_mask&64u)&&!r.tone_hz))return Outcome::Invalid;
    auto& v=out;
    v.end_us=timing.end_us;
    v.quality_code=uint8_t(screen::c::Quality::Fresh);
    v.primary_unit=r.unit==1?screen::Unit::Dbfs:screen::Unit::RelativeDb;
    auto& row=v.row;
    row.flags=pv::Fresh;
    if(r.valid_mask&1u)row.primary=r.primary_db10;
    if(r.valid_mask&2u)row.secondary=r.secondary_db10;
    if(r.valid_mask&4u)row.absolute=r.absolute_db10;
    if(r.valid_mask&8u){v.comparison=r.comparison_db10;v.extra|=screen::ComparisonValid;}
    if(r.valid_mask&16u){row.primary_count=r.primary_count;row.flags|=pv::PrimaryBar;}
    if(r.valid_mask&32u){row.secondary_count=r.secondary_count;row.flags|=pv::SecondaryBar;}
    if(r.valid_mask&64u){v.tone_hz=r.tone_hz;v.extra|=screen::ToneValid;}
    // Wire has no guard-outside/frozen/background/continuity flags.
    // Do not invent them; controller must not infer events from this record.
    return Outcome::Ready;
}
#endif
// Compatibility adapter for standalone probes and clients needing full
// provenance. The registered owner needs only the compact local record.
inline Outcome map(bool transaction_ok,wire::Status status,const wire::IndicatorResult& r,
    uint64_t profile,uint64_t channel,uint64_t epoch,uint64_t previous_sequence,
    Timing timing,Received& out){
    out=empty_received();
    cr::Record local=cr::empty();
    const auto outcome=map_compact(transaction_ok,status,r,profile,channel,epoch,previous_sequence,timing,local);
    if(outcome!=Outcome::Ready)return outcome;
    auto& v=out.view;
    v.record.identity={profile,channel,epoch,r.sequence,local.end_us};
    v.record.row=local.row;v.quality=local.quality();v.primary_unit=local.primary_unit;
    v.comparison=local.comparison;v.tone_hz=local.tone_hz;v.extra=local.extra;
    out.remote_ticks=r.end_ticks;out.remote_rate=r.ticks_per_second;
    return outcome;
}
}
