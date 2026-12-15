// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ipc_transaction.hpp"
#include "band_plan.hpp"
#include "../a08_5/presentation_adapter.hpp"
#include "target_state.hpp"
#if !defined(NEPTUN_RF_CAL_ROLE)
#include "visit_average.hpp"
#endif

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
// Exact equivalent of the old 1000 Hz seconds/remainder conversion.
 // Keep its conservative overflow rejection boundary unchanged.
inline Stamp stamp_milliseconds(uint64_t ticks){
    constexpr uint64_t max_ticks=(UINT64_MAX/1000000u)*1000u-1u;
    if(ticks>max_ticks)return {};
    return {true,ticks,ticks*1000u,1000};
}
// Peak excess above the mean envelope, not raw CW power. Keep only
// qualified observations; elapsed wall time ages the display, not RF samples.
inline double pulse_decay(double x){return compact_math::exp(-x);}
struct PulseMemory {
    double held{};
    uint64_t peak_us{},last_us{};
    bool valid{};
    void reset(){valid=false;held=0;peak_us=last_us=0;}
    double update_mean(double mean,uint32_t peak_power,uint64_t now,const ch::Settings& cfg){
        return update_peak(mean,compact_math::sqrt_uint(peak_power),now,cfg);
    }
    double update_peak(double mean,double peak,uint64_t now,const ch::Settings& cfg){
#if defined(NEPTUN_A09_FAST_INDICATION)
        return update_excess<false>(std::max<double>(0.0,peak-mean),now,cfg);
    }
    template<bool Fast>
    double update_excess(double excess,uint64_t now,const ch::Settings& cfg){
#else
        const double excess=std::max<double>(0.0,peak-mean);
#endif
        if(!valid||now<last_us||now-last_us>cfg.max_age_us||excess>=held){
            held=excess;peak_us=now;
        }else{
            const double age=double(now-peak_us)*1e-6;
            const double dt=double(now-last_us)*1e-6;
            const double release=std::min(dt,std::max<double>(0.0,age-cfg.peak.hold));
#if defined(NEPTUN_A09_FAST_INDICATION)
            if constexpr(Fast)held=compact_math::indicator_decay(excess,held,release,cfg.peak.release);
            else
#endif
                held=compact_math::decay_toward(excess,held,release,cfg.peak.release);
            // Strictly below one envelope mean quantum for either
            // legacy Q4 or fractional Q8 at its maximum count.
            static_assert(bm::max_count*16u<(1u<<22)&&
                fractional_moments::max_count*256u==(1u<<22),"tail bound");
            if(!compact_math::bits(excess)&&compact_math::bits(release)&&
               uint32_t(compact_math::bits(held)>>32)<0x3e900000u)held=0;
        }
        last_us=now;valid=true;return held;
    }
    double update(const bm::Block& b,uint64_t now,const ch::Settings& cfg){
        return update_mean(double(b.sum_q4)/(16.0*b.count),b.peak_power,now,cfg);
    }
};
struct Context {
    bool owned_and_authorized{};
    bool qualified_background{};
    uint32_t applied_sample_rate{};
    PulseMemory* pulse{};
    const band_plan::Slice* expected_slice{};
    uint32_t moment_rate{};
#if !defined(NEPTUN_RF_CAL_ROLE)
    visit_average::Average* average{};
    unsigned average_depth{};
#endif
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
#if defined(NEPTUN_A09_LINEAR_ACT)
inline int32_t round_small(double x){return compact_math::round_small(x);}
#else
// Exact signed rounding of finite binary64 values with |x| <= 65536.
// The rounding bit is in the high word throughout that range. No floating
// addition of 0.5 (which could round a predecessor onto the half boundary).
#if defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline int32_t round_small(double x){
    const uint32_t high=uint32_t(compact_math::bits(x)>>32);
    const int e=int((high>>20)&0x7ffu)-1023;
    if(e< -1||e>16)return 0; // outside caller's qualified range
    const uint32_t m=e==-1?1u:
        ((0x100000u|(high&0xfffffu))+(1u<<(19-e)))>>(20-e);
    return high&0x80000000u?-int32_t(m):int32_t(m);
}
#endif
// Same sentinels, exact binary64 multiply and range tests as decimal_db.
#if defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline pv::Db10 decimal_db_native(bool valid,double db){
    if(!valid)return pv::unavailable;
    const uint64_t u=compact_math::bits(db);
    if((u&0x7ff0000000000000ULL)==0x7ff0000000000000ULL)
        return u==0xfff0000000000000ULL?pv::zero_power:pv::unavailable;
#if defined(NEPTUN_A09_LINEAR_ACT)
    static_assert(pv::finite_min<0&&pv::finite_max>0,"signed finite range");
    if(u>>63){
        if(u>compact_math::bits((double(pv::finite_min)-0.5)/10))return pv::below_range;
    }else if(u>compact_math::bits((double(pv::finite_max)+0.5)/10))return pv::above_range;
#else
    if(db<(double(pv::finite_min)-0.5)/10)return pv::below_range;
    if(db>(double(pv::finite_max)+0.5)/10)return pv::above_range;
#endif
    const int32_t q=round_small(db*10);
    if(q<pv::finite_min)return pv::below_range;
    if(q>pv::finite_max)return pv::above_range;
    return pv::Db10(q);
}
// Native wire projection: identical to adapt()+project(), without the
// intermediate UI-only ViewRecord. Preserve every independent validity bit.
template<bool KnownState=false>
#if defined(NEPTUN_A09_SPLIT_PIPELINE) && defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline bool project_snapshot_levels(const ch::Snapshot& s,Level act,Bar act_bar,
                                    pv::Identity id,ch::Mode mode,
                                    const Stamp& stamp,wire::IndicatorResult& r){
    if(s.quality!=ch::Quality::Fresh||s.sequence!=id.sequence||s.end_us!=id.end_us||
       !id.profile||!id.channel||!id.epoch||!id.sequence||
       !stamp.qualified||!stamp.ticks_per_second)return false;
    r={};
    r.profile=id.profile;r.channel=id.channel;r.sequence=id.sequence;
    r.end_ticks=stamp.end_ticks;r.ticks_per_second=stamp.ticks_per_second;
    r.quality=1;r.unit=mode==ch::Mode::Auto?3:1;
    const auto primary=decimal_db_native(s.display_avg.valid,s.display_avg.db);
    const auto secondary=decimal_db_native(act.valid,act.db);
    // In MANUAL/GUARD the absolute and primary levels are the same
    // measurement. Also handle arbitrary independent synthetic snapshots.
    pv::Db10 absolute;
    if constexpr(KnownState){
        // Only State's combined path: MANUAL/GUARD assign display_avg=avg.
        // AUTO can have independent primary and absolute measurements.
        absolute=mode!=ch::Mode::Auto?primary:decimal_db_native(s.avg.valid,s.avg.db);
    }else{
        absolute=s.avg.valid==s.display_avg.valid&&
            compact_math::bits(s.avg.db)==compact_math::bits(s.display_avg.db)?
            primary:decimal_db_native(s.avg.valid,s.avg.db);
    }
    if(pv::finite(primary)){
        r.primary_db10=primary;r.valid_mask|=1u;
        if(s.avg_bar.valid&&s.avg_bar.lit<=60u){
            r.primary_count=s.avg_bar.lit;r.valid_mask|=16u;
        }
    }
    if(pv::finite(secondary)){
        r.secondary_db10=secondary;r.valid_mask|=2u;
        if(act_bar.valid&&act_bar.lit<=60u){
            r.secondary_count=act_bar.lit;r.valid_mask|=32u;
        }
    }
    if(pv::finite(absolute)){r.absolute_db10=absolute;r.valid_mask|=4u;}
    if(s.comparison.valid){
        const auto comparison=decimal_db_native(true,s.comparison.delta_db);
        if(pv::finite(comparison)){r.comparison_db10=comparison;r.valid_mask|=8u;}
    }
    if((r.valid_mask&1u)&&s.level_tone.audible&&
       s.level_tone.hz>=1.0&&s.level_tone.hz<=65535.0){
        r.tone_hz=uint16_t(round_small(s.level_tone.hz));
        if(r.tone_hz)r.valid_mask|=64u;
    }
    return wire::result_valid(r);
}
inline bool project_snapshot(const ch::Snapshot& s,pv::Identity id,ch::Mode mode,
                             const Stamp& stamp,wire::IndicatorResult& r){
    return project_snapshot_levels(s,s.act,s.act_bar,id,mode,stamp,r);
}
// Conservative linear-domain rejection before a costly second logarithm.
// For bounded, valid ADC amplitudes a factor-of-two separation is over
// 6 dB in squared-amplitude level, far above the compact log error.
// Equal amplitudes produce the same squared input and same dB result.
// Near the boundary, or for any nonqualified input, use the original
// logarithmic comparison. This is not an RF threshold or sensitivity gate.
#if defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline bool pulse_may_raise(Level current,double activity,double pulse){
    const uint64_t a=compact_math::bits(activity),p=compact_math::bits(pulse);
    constexpr uint64_t upper=0x4066c00000000000ULL,negative_zero=0x8000000000000000ULL;
    if(!current.valid||(a>upper&&a!=negative_zero)||(p>upper&&p!=negative_zero))return true;
    if((p<<1)==0||p==a)return false;
    // Positive normal binary64 encodings are ordered. Halving a number
    // with exponent >=2 is exactly subtracting one exponent unit.
    // Preserve the old logarithmic comparison for subnormal boundaries
    // and signed-zero activity rather than approximating their arithmetic.
    if(a<0x0020000000000000ULL||a==negative_zero)return true;
    return p>a-0x0010000000000000ULL;
}
// Exact same final level as the previous two-log selector. Only skip
// the first log when both amplitudes are bounded and strictly separated
// by > 2:1, so the >6 dB margin dwarfs the existing compact log error.
// The conservative normal lower limit also excludes underflow. All
// near-boundary and exceptional values take the original checked path.
#if defined(NEPTUN_A09_PREPARED)
#if defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline Level prepared_activity(double activity,double pulse){
    const uint64_t a=compact_math::bits(activity),p=compact_math::bits(pulse);
    constexpr uint64_t upper=0x4066c00000000000ULL,lower=0x3d70000000000000ULL;
    if(a>=lower&&a<=upper&&p<=upper&&p>a+0x0010000000000000ULL)
        return compact_math::dbfs(pulse*pulse);
    const auto current=compact_math::dbfs(activity*activity);
    if(pulse_may_raise(current,activity,pulse)){
        const auto level=compact_math::dbfs(pulse*pulse);
        if(level.valid&&(!current.valid||level.db>current.db))return level;
    }
    return current;
}
#endif
#if defined(NEPTUN_A09_LINEAR_ACT)
// Finite validated fractional moments and PulseMemory yield nonnegative
// finite amplitudes (including +0). Compare in linear domain first.
// Keep both exact logs within a conservative 4096-binary64-ULP interval
// to retain the old comparison even at compact polynomial boundaries.
// This is an ACT-only projection; AVG/AUTO/GUARD/AUDIO do not consume it.
#if defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline Level linear_activity(double activity,double pulse,double step){
    const uint64_t a=compact_math::bits(activity),p=compact_math::bits(pulse);
    const uint64_t hi=std::max(a,p),lo=std::min(a,p);
    const double amplitude=compact_math::number(hi),power=amplitude*amplitude;
    if(hi!=lo&&hi-lo<=4096){
        const auto x=compact_math::dbfs(power);
        const double v=compact_math::number(lo);
        const auto y=compact_math::dbfs(v*v);
        return y.valid&&(!x.valid||y.db>x.db)?y:x;
    }
#if defined(NEPTUN_A09_LINEAR_ACT_FP32)
    return compact_math::indicator_dbfs(power,step);
#else
    (void)step;return compact_math::dbfs(power);
#endif
}
#endif
#if defined(NEPTUN_A09_COMMON_ENERGY)
// ACT-only projection. AVG, threshold decisions, tone and the exact
// PulseMemory history retain the existing independent calculations.
inline Level energy_activity(double amplitude,double pulse,float power,bool eligible,double step){
    if(!eligible)return linear_activity(amplitude,pulse,step);
    const float peak=float(pulse);
    const float p=std::max(power,peak*peak);
    if(p>=0x1p-100f&&p<=32768.0f)
        return {true,double(compact_math::visual_dbfs(p))};
    // Keep exact classification and exceptional/tiny-power behavior.
    return compact_math::dbfs(std::max(double(power),pulse*pulse));
}
#endif
// Only one already-configured laboratory channel. The caller owns the
// serialized IPC endpoint, applied RX configuration and the clock callback.
// The capture callback's non-Fault returns certify physical retirement;
// a Fault must never be converted into an ordinary no-data response.
// Precondition: request is the exact local value returned by accept()
// for this producer, with no concurrent writer. The pinned producer still
// checks the accepted identity on completion. All context checks follow.
template<bool NativeFinite=false,class Block=bm::Block,bool CombinedActivity=false,class State,class Acquire,class Clock>
bool serve_accepted(wire::IndicatorProducer& producer,const wire::IndicatorRequest& request,
                    State& channel,uint64_t& sequence,Context context,Acquire acquire,Clock clock){
    if(producer.state()!=wire::State::Pending)return false;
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
    constexpr bool fractional=std::is_same<Block,fractional_moments::Block>::value;
    static_assert(!fractional||NativeFinite,"fractional finite owner only");
    static_assert(!CombinedActivity||(NativeFinite&&fractional),"combined ACT is native fractional only");
    Block block{};
    const auto status=acquire(block);
    if(status==Capture::Fault)return producer.complete(wire::Status::Fault,nullptr,false);
    if(status==Capture::NoData||status==Capture::DmaError){
        if(context.pulse)context.pulse->reset();
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(context.average)context.average->reset();
#endif
        return producer.complete(status==Capture::NoData?wire::Status::NoData:wire::Status::DmaError,nullptr,true);
    }
    if(status!=Capture::Complete)return producer.complete(wire::Status::Fault,nullptr,false);
    const auto stamp=clock();
    if(!stamp.qualified||!stamp.ticks_per_second)
        return producer.complete(wire::Status::Fault,nullptr,false);
    std::conditional_t<fractional,target_state::FractionalMeasurement,ch::Measurement> measurement{};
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
#if !defined(NEPTUN_RF_CAL_ROLE)
    if constexpr(fractional&&NativeFinite){
        if(context.average){
            visit_average::Result mean{};
            if(cfg.mode!=ch::Mode::Manual||!fractional_moments::valid(block)||block.rail_count||
               !context.average->push(block.sum_power,block.count,context.average_depth,
                                      stamp.end_us,cfg.max_age_us,mean)){
                context.average->reset();
                if(context.pulse)context.pulse->reset();
                return producer.complete(wire::Status::NoData,nullptr,true);
            }
            if(mean.count!=block.count){
                measurement.average_power=mean.power;measurement.average_count=mean.count;
            }
        }
    }
#endif
    const auto accepted=[&](){
        if constexpr(CombinedActivity){
#if defined(NEPTUN_A09_COMMON_ENERGY)
            return channel.accept_finite_combined(measurement,[&](double mean,double amplitude,float power,bool eligible){
                const double peak=context.pulse?context.pulse->update_peak(mean,
                    compact_math::sqrt_uint(block.peak_power)*0x1p-8,stamp.end_us,cfg):0.0;
                return energy_activity(amplitude,peak,power,eligible,cfg.act_scale.step);
            });
#elif defined(NEPTUN_A09_FAST_INDICATION)
            return channel.accept_finite_combined(measurement,[&](double mean,double amplitude){
                double peak=0;
                if(context.pulse){
                    if(cfg.act_scale.step>=0.1)
                        peak=context.pulse->template update_excess<true>(
                            compact_math::indicator_pulse_excess(block.peak_power,block.count,block.sum_envelope),
                            stamp.end_us,cfg);
                    else peak=context.pulse->update_peak(mean,compact_math::sqrt_uint(block.peak_power)*0x1p-8,stamp.end_us,cfg);
                }
                const double a=std::max(amplitude,peak);
                return compact_math::indicator_dbfs(a*a,cfg.act_scale.step);
            });
#elif defined(NEPTUN_A09_LINEAR_ACT)
            return channel.accept_finite_combined(measurement,[&](double mean,double amplitude){
                const double peak=context.pulse?context.pulse->update_peak(mean,
                    compact_math::sqrt_uint(block.peak_power)*0x1p-8,stamp.end_us,cfg):0.0;
                return linear_activity(amplitude,peak,cfg.act_scale.step);
            });
#elif defined(NEPTUN_A09_PREPARED)
            return channel.accept_finite_combined(measurement,[&](double mean,double amplitude){
                if(!context.pulse)return compact_math::dbfs(amplitude*amplitude);
                const double peak=context.pulse->update_peak(mean,
                    compact_math::sqrt_uint(block.peak_power)*0x1p-8,stamp.end_us,cfg);
                return prepared_activity(amplitude,peak);
            });
#else
            return channel.accept_finite_combined(measurement,[&](Level act,double mean,double amplitude){
                if(!context.pulse)return act;
                const double peak=context.pulse->update_peak(mean,
                    compact_math::sqrt_uint(block.peak_power)*0x1p-8,stamp.end_us,cfg);
                // Preserve the exact legacy comparison, including the
                // logarithmic near-boundary path. Only the redundant
                // preliminary LED calculation is removed.
                if(pulse_may_raise(act,amplitude,peak)){
                    const auto level=compact_math::dbfs(peak*peak);
                    if(level.valid&&(!act.valid||level.db>act.db))return level;
                }
                return act;
            });
#endif
        }else if constexpr(NativeFinite)return channel.accept_finite(measurement);
        else return channel.accept(measurement);
    }();
    if(accepted!=ch::Publish::Accepted){
        if(context.pulse)context.pulse->reset();
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(context.average)context.average->reset();
#endif
        return producer.complete(wire::Status::NoData,nullptr,true);
    }
    const pv::Identity id{ticket.profile_generation,ticket.id,ticket.epoch,sequence,stamp.end_us};
    wire::IndicatorResult result{};
    bool projected;
    if constexpr(NativeFinite){
        const auto* snapshot=channel.fresh_snapshot(stamp.end_us);
        if(!snapshot){
#if !defined(NEPTUN_RF_CAL_ROLE)
            if(context.average)context.average->reset();
#endif
            return producer.complete(wire::Status::NoData,nullptr,true);
        }
        auto act=snapshot->act;
        auto bar=snapshot->act_bar;
        if constexpr(!CombinedActivity)if(context.pulse){
            const double peak=context.pulse->update_peak(channel.accepted_envelope(),
                compact_math::sqrt_uint(block.peak_power)*(fractional?0x1p-8:1.0),stamp.end_us,cfg);
            if(pulse_may_raise(act,channel.accepted_activity_amplitude(),peak)){
                const auto level=compact_math::dbfs(peak*peak);
                if(level.valid&&(!act.valid||level.db>act.db)){
                    act=level;bar=target_state::led_configured(level,cfg.act_scale);
                }
            }
        }
        projected=project_snapshot_levels<CombinedActivity>(*snapshot,act,bar,id,cfg.mode,stamp,result);
    }else{
        auto snapshot=channel.snapshot(stamp.end_us);
        if(context.pulse&&snapshot.quality==ch::Quality::Fresh){
            const double peak=context.pulse->update(block,stamp.end_us,cfg);
            const auto level=compact_math::dbfs(peak*peak);
            if(level.valid&&(!snapshot.act.valid||level.db>snapshot.act.db)){
                snapshot.act=level;snapshot.act_bar=neptun_indicator::led(level,cfg.act_scale);
            }
        }
        projected=project(sc::adapt(snapshot,id,cfg.mode),stamp,result);
    }
    if(!projected){
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(context.average)context.average->reset();
#endif
        return producer.complete(wire::Status::NoData,nullptr,true);
    }
    return producer.complete(wire::Status::Complete,&result,true);
}
template<bool NativeFinite=false,class State,class Acquire,class Clock>
bool serve(wire::IndicatorProducer& producer,State& channel,uint64_t& sequence,
           Context context,Acquire acquire,Clock clock){
    wire::IndicatorRequest request{};
    if(!producer.accept(request))return false;
    return serve_accepted<NativeFinite>(producer,request,channel,sequence,context,acquire,clock);
}
}
