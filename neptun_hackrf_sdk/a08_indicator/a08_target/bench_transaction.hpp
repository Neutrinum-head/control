// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ipc_transaction.hpp"
#include "band_plan.hpp"
#include "../a08_5/presentation_adapter.hpp"

namespace neptun_indicator::bench_transaction {
namespace wire=neptun_ipc;
namespace ch=neptun_indicator::channel;
namespace bm=neptun_indicator::bounded;
namespace sc=neptun_indicator::screen;
namespace pv=neptun_indicator::presentation;
enum class Capture:uint8_t { Complete, NoData, DmaError, Fault };
struct Stamp {
    bool qualified{};
    uint64_t end_ticks{},end_us{};
    uint32_t ticks_per_second{};
};
// Peak excess above the mean envelope, not raw CW power. Keep only
// qualified observations; elapsed wall time ages the display, not RF samples.
// Bounded fast release factor. Preserve exact double math outside the
// interval independently validated against libm; never truncate small tails.
inline double pulse_decay(double x){
    if(x<1e-6)return 1-x;
    if(!(x<=16.0))return std::exp(-x);
    float y=float(x);
    unsigned halves=0;
    while(y>0.125f){y*=0.5f;++halves;}
    float p=1.0f-y*(1.0f-y*(0.5f-y*(1.0f/6-y*(1.0f/24-y*(1.0f/120)))));
    while(halves){p*=p;--halves;}
    return double(p);
}
struct PulseMemory {
    double held{};
    uint64_t peak_us{},last_us{};
    bool valid{};
    void reset(){valid=false;held=0;peak_us=last_us=0;}
    double update(const bm::Block& b,uint64_t now,const ch::Settings& cfg){
        const double mean=double(b.sum_q4)/(16.0*b.count);
        const double peak=std::sqrt(double(b.peak_power));
        const double excess=std::max<double>(0.0,peak-mean);
        if(!valid||now<last_us||now-last_us>cfg.max_age_us||excess>=held){
            held=excess;peak_us=now;
        }else{
            const double age=double(now-peak_us)*1e-6;
            const double dt=double(now-last_us)*1e-6;
            const double release=std::min(dt,std::max<double>(0.0,age-cfg.peak.hold));
            held=excess+(held-excess)*pulse_decay(release/cfg.peak.release);
        }
        last_us=now;valid=true;return held;
    }
};
struct Context {
    bool owned_and_authorized{};
    bool qualified_background{};
    uint32_t applied_sample_rate{};
    PulseMemory* pulse{};
    const band_plan::Slice* expected_slice{};
    uint32_t moment_rate{};
};
// Transcode only finite levels supported by the pinned CORE wire. In
// particular zero-power (-infinity) is NOT an invented finite level.
inline bool project(const sc::ViewRecord& v,const Stamp& stamp,wire::IndicatorResult& r){
    if(v.quality!=ch::Quality::Fresh||!(v.record.row.flags&pv::Fresh)||
       !stamp.qualified||!stamp.ticks_per_second)return false;
    const auto& row=v.record.row;
    r={};
    r.profile=v.record.identity.profile;r.channel=v.record.identity.channel;
    r.sequence=v.record.identity.sequence;r.end_ticks=stamp.end_ticks;
    r.ticks_per_second=stamp.ticks_per_second;r.quality=1;
    r.unit=v.primary_unit==sc::Unit::Dbfs?1:3;
    if(pv::finite(row.primary)){
        r.primary_db10=row.primary;r.valid_mask|=1u;
        if((row.flags&pv::PrimaryBar)&&row.primary_count<=60u){
            r.primary_count=row.primary_count;r.valid_mask|=16u;
        }
    }
    if(pv::finite(row.secondary)){
        r.secondary_db10=row.secondary;r.valid_mask|=2u;
        if((row.flags&pv::SecondaryBar)&&row.secondary_count<=60u){
            r.secondary_count=row.secondary_count;r.valid_mask|=32u;
        }
    }
    if(pv::finite(row.absolute)){r.absolute_db10=row.absolute;r.valid_mask|=4u;}
    if((v.extra&sc::ComparisonValid)&&pv::finite(v.comparison)){
        r.comparison_db10=v.comparison;r.valid_mask|=8u;
    }
    if((r.valid_mask&1u)&&(v.extra&sc::ToneValid)&&v.tone_hz){
        r.tone_hz=v.tone_hz;r.valid_mask|=64u;
    }
    return wire::result_valid(r);
}
// Only one already-configured laboratory channel. The caller owns the
// serialized IPC endpoint, applied RX configuration and the clock callback.
// The capture callback's non-Fault returns certify physical retirement;
// a Fault must never be converted into an ordinary no-data response.
template<class Acquire,class Clock>
bool serve(wire::IndicatorProducer& producer,ch::State& channel,uint64_t& sequence,
           Context context,Acquire acquire,Clock clock){
    wire::IndicatorRequest request{};
    if(!producer.accept(request))return false;
    const auto ticket=channel.ticket();
    const auto& cfg=channel.settings();
    if(!context.owned_and_authorized||!context.applied_sample_rate||
       !ticket.epoch||ticket.profile_generation!=request.profile||ticket.id!=request.channel||
       cfg.range.start<0||cfg.range.stop<0||
       (context.expected_slice?context.expected_slice->start:uint64_t(cfg.range.start))!=request.start_hz||
       (context.expected_slice?context.expected_slice->stop:uint64_t(cfg.range.stop))!=request.stop_hz||
       request.start_hz<uint64_t(cfg.range.start)||request.stop_hz>uint64_t(cfg.range.stop)||
       sequence==UINT64_MAX)
        return producer.complete(wire::Status::Fault,nullptr,false);
    bm::Block block{};
    const auto status=acquire(block);
    if(status==Capture::Fault)return producer.complete(wire::Status::Fault,nullptr,false);
    if(status==Capture::NoData||status==Capture::DmaError){
        if(context.pulse)context.pulse->reset();
        return producer.complete(status==Capture::NoData?wire::Status::NoData:wire::Status::DmaError,nullptr,true);
    }
    if(status!=Capture::Complete)return producer.complete(wire::Status::Fault,nullptr,false);
    const auto stamp=clock();
    if(!stamp.qualified||!stamp.ticks_per_second)
        return producer.complete(wire::Status::Fault,nullptr,false);
    ch::Measurement measurement{};
    measurement.ticket=ticket;
    measurement.sequence=++sequence;
    measurement.end_us=stamp.end_us;
    const uint32_t moment_rate=context.moment_rate?context.moment_rate:context.applied_sample_rate;
    if(moment_rate!=context.applied_sample_rate&&
       (uint64_t(moment_rate)*2!=context.applied_sample_rate))
        return producer.complete(wire::Status::Fault,nullptr,false);
    measurement.observed_seconds=double(block.count)/double(moment_rate);
    measurement.contiguous=false; // finite F7 captures are separated by gaps
    measurement.qualified_background=context.qualified_background;
    measurement.moments=block;
    if(channel.accept(measurement)!=ch::Publish::Accepted){
        if(context.pulse)context.pulse->reset();
        return producer.complete(wire::Status::NoData,nullptr,true);
    }
    auto snapshot=channel.snapshot(stamp.end_us);
    if(context.pulse&&snapshot.quality==ch::Quality::Fresh){
        const double peak=context.pulse->update(block,stamp.end_us,cfg);
        const auto level=neptun_indicator::dbfs(peak*peak);
        if(level.valid&&(!snapshot.act.valid||level.db>snapshot.act.db)){
            snapshot.act=level;snapshot.act_bar=neptun_indicator::led(level,cfg.act_scale);
        }
    }
    const auto view=sc::adapt(snapshot,
        {ticket.profile_generation,ticket.id,ticket.epoch,sequence,stamp.end_us},cfg.mode);
    wire::IndicatorResult result{};
    if(!project(view,stamp,result))return producer.complete(wire::Status::NoData,nullptr,true);
    return producer.complete(wire::Status::Complete,&result,true);
}
}
