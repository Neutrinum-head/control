// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "settings_validation.hpp"
#include "target_policy.hpp"
#include "band_moments.hpp"
// Local mirror of the channel reference state; identical lifecycle and
// integer moment inputs, compact scalar math only. No wire/layout changes.
namespace neptun_indicator::target_state {
namespace bm=neptun_indicator::bounded;
namespace pol=neptun_indicator::target_policy;
using channel::Settings;
using channel::Mode;
using channel::Quality;
using channel::Publish;
using channel::Ticket;
using channel::Measurement;
using channel::Snapshot;
namespace fm=neptun_indicator::fractional_moments;
struct FractionalMeasurement {
    Ticket ticket{};
    uint64_t sequence{},end_us{};
    double observed_seconds{};
    bool contiguous{},qualified_background{};
    fm::Block moments{};
#if !defined(NEPTUN_RF_CAL_ROLE)
    uint64_t average_power{};
    uint32_t average_count{};
#endif
};
// With no prior LED sample, x is nonnegative and bounded by uint32_t.
 // Truncation of x+0.5 is exactly floor(x+0.5); no libm floor is required.
#if defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline Bar led_configured(Level l,const Scale& s){
    if(!l.valid||(!settings_validation::finite(l.db)&&
       compact_math::bits(l.db)!=0xfff0000000000000ULL))return {};
    const double x=std::clamp<double>((l.db-s.low)/s.step,0.0,double(s.segments));
    return {true,uint32_t(x+0.5)};
}
inline Bar led_fresh(Level l,const Scale& s){
    return settings_validation::scale(s)?led_configured(l,s):Bar{};
}
#if defined(NEPTUN_A09_COMMON_ENERGY)
// Prepare the bounded UI projection once after immutable settings
// validation. Zero inverse span/step denotes exact custom fallback.
// No stored profile, shared-memory or CORE wire layout changes.
struct VisualScale {
    float low{},inverse{};
    static VisualScale prepare(const Scale& s){
        if(s.segments!=60||s.low< -120.0||s.low>3.0||
           s.step<1.0/60.0||s.step>2.05)return {};
        return {float(s.low),1.0f/float(s.step)};
    }
    Bar project(Level l,const Scale& s)const{
        if(!inverse)return led_configured(l,s);
        if(!l.valid)return {};
        const uint64_t u=compact_math::bits(l.db),m=u&0x7fffffffffffffffULL;
        if(m>=0x7ff0000000000000ULL)
            return u==0xfff0000000000000ULL?Bar{true,0}:Bar{};
        if(m>=compact_math::bits(256.0))return {true,(u>>63)?0u:60u};
        const float x=std::clamp((float(l.db)-low)*inverse,0.0f,60.0f);
        return {true,uint32_t(x+0.5f)};
    }
};
struct VisualTone {
    float high{},inverse{},log_span{},max_hz{};
    static VisualTone prepare(const ToneConfig& c,const compact_math::ToneEndpoints& e){
        // Preserve arbitrary valid Settings by falling back outside
        // this tested display/audio domain, including wire endpoints.
        if(c.low< -120.0||c.high>120.0||c.high-c.low<20.0||
           c.min_hz<2.0||c.max_hz>65534.0)return {};
        const float span=float(c.high)-float(c.low);
        const float delta=float(e.high_log-e.low_log);
        if(!(span>0.0f&&delta>=0.0f&&delta<=16.0f))return {};
        return {float(c.high),1.0f/span,delta,float(c.max_hz)};
    }
    Tone project(Level l,const ToneConfig& c,const compact_math::ToneEndpoints& e)const{
        // Exact squelch and validity decision: not a visual tolerance.
        if(!l.valid||!settings_validation::finite(l.db)||l.db<c.squelch)return {};
        if(!inverse)return compact_math::tone_configured(l,c,e);
        const uint64_t u=compact_math::bits(l.db);
        const float x=(u&0x7fffffffffffffffULL)>=compact_math::bits(256.0)?
            ((u>>63)?1.0f:0.0f):std::clamp((high-float(l.db))*inverse,0.0f,1.0f);
        float factor;
        if(!compact_math::fp32::release_exp(-x*log_span,factor))
            return compact_math::tone_configured(l,c,e);
        return {true,double(max_hz*factor)};
    }
};
#endif
// Finite ADC mean power is bounded by integer moment validation.
// Use FP32 only when the full output interval lies in the same 0.1-dB
// wire cell and, if needed, the same LED cell. General snapshot math,
// audio interpolation and reference comparisons retain binary64.
// This function accepts the already computed power, not another capture.
#if defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline bool finite_avg_fp32(double power,const Scale* scale,Level& result,Bar& bar){
    if(!(power>=1.0/131071.0&&power<=32768.0))return false;
    float db10;
    if(!compact_math::fp32::power_db10(float(power)*0x1p-14f,db10))return false;
    // Observed worst log error <0.00035 db10; allow additional
    // binary32 power conversion and guard with 0.003 db10.
    const int q=int(db10+(db10>=0?0.5f:-0.5f));
    if(std::abs(db10-float(q))>=0.497f)return false;
    const double db=double(db10)*0.1;
    if(scale){
        const auto lower=led_configured({true,db-0.0003},*scale);
        const auto upper=led_configured({true,db+0.0003},*scale);
        if(lower.valid!=upper.valid||lower.lit!=upper.lit)return false;
        bar=lower;
    }
    result={true,db};return true;
}
// The native transaction may supply its final ACT level before any LED
// conversion. The ordinary state API keeps the unadjusted measurement
// and remains the independent reference path.
struct UnadjustedActivity {
#if defined(NEPTUN_A09_PREPARED) || defined(NEPTUN_A09_LINEAR_ACT)
    Level operator()(double,double amplitude)const{return compact_math::dbfs(amplitude*amplitude);}
#else
    Level operator()(Level level,double,double)const{return level;}
#endif
};
// Count is validated before normalization: 1..16384. Q8 and Q16
// denominators are exactly representable normal binary64 values.
inline double q16_denominator(double q8){
    return compact_math::number(compact_math::bits(q8)+(uint64_t(8)<<52));
}
// Both levels use one validated fractional sample count; no new capture
// or FP32 approximation at the GUARD / AUDIO decision boundary.
struct FiniteLevels {double raw,envelope;};
inline FiniteLevels finite_levels(const fm::Block& b,double q8){
    return {double(b.sum_power)/q16_denominator(q8),double(b.sum_envelope)/q8};
}
// Production finite DMA never carries DisplayPeak continuity across a
// capture gap. Use the accepted activity scalar itself instead of writing
// a second Peak/remaining/generation record. PulseMemory remains the
// independent wall-clock history. The general State stays the oracle.
template<bool NativeFiniteOnly=false>
class StateBase {
public:
    bool configure(const Settings& s,neptun_core::Hz lo,neptun_core::Hz hi) {
        if(!settings_validation::compact(s,lo,hi))return false;
        return apply_config(s);
    }
    bool configure(const settings_validation::CheckedSettings& checked,neptun_core::Hz lo,neptun_core::Hz hi){
        const auto* s=checked.get(lo,hi);
        return s&&apply_config(*s);
    }
private:
    bool apply_config(const Settings& s){
        if(!can_advance())return false;
        settings_=s;
        if(s.audio)tone_endpoints_=compact_math::tone_endpoints(s.tone_scale);
#if defined(NEPTUN_A09_COMMON_ENERGY)
        visual_avg_=VisualScale::prepare(s.avg_scale);
        visual_act_=VisualScale::prepare(s.act_scale);
        visual_tone_=s.audio?VisualTone::prepare(s.tone_scale,tone_endpoints_):VisualTone{};
#endif
        configured_=true;++epoch_;config_generation_=epoch_;
        background_.reset();reference_.reset();learning_=false;
#if defined(NEPTUN_A09_FAST_INDICATION)
        background_level_={};
#endif
        clear_observation();return true;
    }
public:
    bool configured() const{return configured_;}
    const Settings& settings() const{return settings_;}
    bool enabled() const{return enabled_;}
    bool running() const{return running_;}
    bool can_set_running(bool on) const {
        return !on||(configured_&&(running_||can_advance()));
    }
    bool set_running(bool on) {
        if(!can_set_running(on))return false;
        if(running_!=on){
            running_=on;if(can_advance())++epoch_;
            learning_=false;clear_observation();
        }
        return true;
    }
    bool set_enabled(bool on) {
        if(on&&(!configured_||(!enabled_&&!can_advance())))return false;
        if(enabled_!=on){
            enabled_=on;if(can_advance())++epoch_;
            learning_=false;clear_observation();
        }
        return true;
    }
    Ticket ticket() const {
        if(!configured_||!enabled_||!running_)return {};
        return {settings_.profile_generation,settings_.id,epoch_};
    }
    bool begin_reference() {
        if(!ticket().epoch||settings_.mode!=Mode::Guard)return false;
        reference_.reset();learning_=true;
        last_.guard_frozen=false;last_.comparison={};return true;
    }
    bool freeze_reference() {
        if(!learning_||!reference_.freeze())return false;
        learning_=false;last_.guard_frozen=true;last_.comparison={};return true;
    }
    Publish accept(const Measurement& m) {return accept_impl<true>(m);}
    // The current finite DMA acquisition always declares gaps. Reject an
    // accidental continuous measurement; the general path remains intact.
    Publish accept_finite(const Measurement& m) {
        if(m.contiguous)return Publish::Rejected;
        return accept_impl<false>(m);
    }
    Publish accept_finite(const FractionalMeasurement& m) {
        if(m.contiguous)return Publish::Rejected;
        return accept_impl<false>(m);
    }
    template<class Adjust>
    Publish accept_finite_combined(const FractionalMeasurement& m,Adjust adjust){
        if(m.contiguous)return Publish::Rejected;
#if defined(NEPTUN_A09_COMMON_ENERGY)
        if constexpr(std::is_invocable<Adjust,double,double,float,bool>::value)
            return accept_impl<false,false,false,true>(m,adjust);
        else return accept_impl<false>(m,adjust);
#elif defined(NEPTUN_A09_FAST_INDICATION)
        return accept_impl<false,false,true>(m,adjust);
#elif defined(NEPTUN_A09_ADAPTIVE)
        return accept_impl<false,true>(m,adjust);
#else
        return accept_impl<false>(m,adjust);
#endif
    }
private:
    template<bool MayBeContinuous,bool Adaptive=false,bool Fast=false,bool Energy=false,class M,class Adjust=UnadjustedActivity>
    Publish accept_impl(const M& m,Adjust adjust={}) {
        static_assert(!NativeFiniteOnly||!MayBeContinuous,"native finite owner cannot claim continuity");
        constexpr bool fractional=std::is_same<M,FractionalMeasurement>::value;
        const auto t=ticket();
        if(!t.epoch||m.ticket.epoch!=t.epoch||m.ticket.id!=t.id||
           m.ticket.profile_generation!=t.profile_generation||!m.sequence||
           m.sequence<=sequence_||(sequence_&&m.end_us<end_us_))return Publish::Rejected;
        const bool continuous=MayBeContinuous&&last_.quality==Quality::Fresh&&m.contiguous&&
            m.sequence-sequence_==1&&m.end_us-end_us_<=settings_.max_age_us;
        sequence_=m.sequence;end_us_=m.end_us;
        uint64_t variance=0;
        if(!settings_validation::positive(m.observed_seconds)||
           !variance_numerator(m.moments,variance)){
            invalidate(Quality::Invalid);return Publish::InvalidMeasurement;
        }
        if(m.moments.rail_count){invalidate(Quality::Rail);return Publish::InvalidMeasurement;}
        double raw,envelope;
        const double q4n=double(m.moments.count*(fractional?256u:16u));
        if constexpr(fractional){
 #if defined(NEPTUN_A09_HARMONY_FULL)
            const auto levels=finite_levels(m.moments,q4n);
            raw=levels.raw;envelope=levels.envelope;
 #elif defined(NEPTUN_A09_HARMONY)
            static_assert(fm::max_count<=UINT32_MAX/65536u,"Q16 normalization bound");
            raw=double(m.moments.sum_power)/q16_denominator(q4n);
 #elif defined(NEPTUN_A09_STRUCTURAL) || defined(NEPTUN_A09_COMPACT_SQRT)
            static_assert(fm::max_count<=UINT32_MAX/65536u,"Q16 normalization bound");
            raw=double(m.moments.sum_power)/double(m.moments.count*65536u);
#else
            raw=double(m.moments.sum_power)/(double(m.moments.count)*65536.0);
#endif
#if !defined(NEPTUN_A09_HARMONY_FULL)
            envelope=double(m.moments.sum_envelope)/q4n;
#endif
        }else{
            raw=double(m.moments.sum_power)/double(m.moments.count);
            envelope=double(m.moments.sum_q4)/q4n;
        }
#if !defined(NEPTUN_RF_CAL_ROLE)
        if constexpr(fractional&&NativeFiniteOnly&&!MayBeContinuous){
            // The current moments still drive ACT and the physical observation.
            // Only MANUAL AVG uses the independently validated rolling power.
            if(m.average_count){
                if(settings_.mode!=Mode::Manual||m.average_count<=m.moments.count||
                   m.average_count>fm::max_count||m.average_power<m.moments.sum_power||
                   m.average_power-m.moments.sum_power>
                       uint64_t(m.average_count-m.moments.count)*fm::max_power){
                    invalidate(Quality::Invalid);return Publish::InvalidMeasurement;
                }
                raw=double(m.average_power)/double(m.average_count*65536u);
            }
        }
#endif
        // FPU-seeded exact integer remainder path. The binary64 result
        // is unchanged; the general path retains the restoring oracle.
        double sd;
#if defined(NEPTUN_A09_COMMON_ENERGY)
        // UI minimum step is 1 dB / 60 cells. Finer custom scales
        // keep exact fallback; the Settings domain is not restricted.
        [[maybe_unused]] float visual_power=0;
        [[maybe_unused]] bool visual_energy=false;
        if constexpr(Energy){
            static_assert(fractional&&!MayBeContinuous,"finite visual ACT only");
            visual_energy=settings_.act_scale.step>=1.0/60.0;
            if(visual_energy){
                visual_power=compact_math::activity_power(variance,m.moments.count);
                // Observation validity/private state uses amplitude.
                // The final visual projection consumes power directly.
                sd=double(std::sqrt(visual_power));
            }else sd=compact_math::sqrt_uint(variance)/q4n;
        }else
#endif
#if defined(NEPTUN_A09_LINEAR_ACT_FP32)
        // Only the combined native fractional ACT display may approximate
        // the root. The independent finite/general reference is unchanged.
        if constexpr(fractional&&!MayBeContinuous&&!std::is_same<Adjust,UnadjustedActivity>::value){
            sd=settings_.act_scale.step>=0.1?
                double(compact_math::indicator_root(variance)/(float(m.moments.count)*256.0f)):
                compact_math::sqrt_uint(variance)/q4n;
        }else
#endif
        if constexpr(Fast){
            sd=settings_.act_scale.step>=0.1?
                double(compact_math::indicator_root(variance)/float(q4n)):
                compact_math::sqrt_uint(variance)/q4n;
        }else sd=(MayBeContinuous?compact_math::sqrt_uint_restoring(variance):
            compact_math::sqrt_uint(variance))/q4n;
        const double change=continuous?std::abs(envelope-previous_envelope_):0;
#if defined(NEPTUN_A09_COMPACT_SQRT)
        // Validated variance is nonnegative, q4n positive and finite;
        // in the finite-only specialization change is exactly +0.
        const double activity=MayBeContinuous?std::max(sd,change):sd;
#else
        const double activity=std::max(sd,change);
#endif
        avg_=continuous?compact_math::follow(avg_,raw,m.observed_seconds,settings_.response.avg):raw;
        act_=continuous?compact_math::follow(act_,activity,m.observed_seconds,settings_.response.act):activity;
        previous_envelope_=envelope;
        pol::Observation o{config_generation_,m.observed_seconds,raw,act_,true,continuous,m.qualified_background,false};
        // One observation classification for all native finite consumers.
        // Keep synthetic/continuous public reference path independent.
        bool usable_observation=false;
        if constexpr(MayBeContinuous){
            peak_.update(o,settings_.peak);
            if(settings_.mode==Mode::Auto)background_.update(o,settings_.background);
            if(settings_.mode==Mode::Guard&&learning_)reference_.learn(o);
        }else{
            usable_observation=pol::usable(o)&&!o.rail_hit;
            if constexpr(NativeFiniteOnly){
                // The previous finite DisplayPeak value is exactly this
                // accepted amplitude (or +0 when unusable). The Observation
                // above retains the original value for all policy consumers.
                if(!usable_observation)act_=0.0;
            }else peak_.update_finite_prechecked(o,settings_.peak,usable_observation);
            if(settings_.mode==Mode::Auto){
                const bool changed=background_.update_configured(o,settings_.background,usable_observation);
#if defined(NEPTUN_A09_FAST_INDICATION)
                if constexpr(Fast)if(changed)background_level_=compact_math::indicator_dbfs(background_.power(),settings_.avg_scale.step);
#endif
                (void)changed;
            }
            if(settings_.mode==Mode::Guard&&learning_)reference_.learn_configured(o,usable_observation);
        }
        // Only hysteresis reads the preceding bars. Save those fields before
        // writing the new observation directly into the serialized state.
        const Bar previous_avg=continuous?last_.avg_bar:Bar{};
        const Bar previous_act=continuous?last_.act_bar:Bar{};
        auto& next=last_;
        next={};
        next.quality=Quality::Fresh;next.continuous=continuous;
        next.sequence=sequence_;next.end_us=end_us_;
        next.background_ready=background_.power()>0;
        next.guard_frozen=reference_.frozen();
        // Only the serialized combined path can opt in. AUTO and AUDIO
        // retain the unquantized reference math. Guard the wire and LED cells.
        bool fast_avg=false;
        if constexpr(Adaptive&&!MayBeContinuous){
            if(settings_.mode!=Mode::Auto&&!settings_.audio)
                fast_avg=finite_avg_fp32(avg_,&settings_.avg_scale,next.avg,next.avg_bar);
        }
#if defined(NEPTUN_A09_LOG_PAIR)
        double raw_log10=0;
        bool paired=false;
        // Only combined finite transactions; keep ordinary finite and
        // continuous paths as independent reference. Here avg_ == o.power.
        if constexpr(!MayBeContinuous&&!Fast&&!std::is_same<Adjust,UnadjustedActivity>::value){
            if(!fast_avg&&((settings_.mode==Mode::Auto&&next.background_ready)||
                          (settings_.mode==Mode::Guard&&next.guard_frozen&&usable_observation)))
                paired=compact_math::paired_dbfs(avg_,next.avg,raw_log10);
        }
        if(!fast_avg&&!paired){
#else
        if(!fast_avg){
#endif
            if constexpr(Fast){
                next.avg=compact_math::indicator_dbfs(avg_,settings_.avg_scale.step);
                if(settings_.mode!=Mode::Auto&&!indicator_audio_safe(next.avg,0.009))
                    next.avg=compact_math::dbfs(avg_);
            }else next.avg=compact_math::dbfs(avg_);
        }
        const double amplitude=accepted_activity_amplitude();
#if defined(NEPTUN_A09_COMMON_ENERGY)
        if constexpr(Energy)next.act=adjust(envelope,amplitude,visual_power,visual_energy);
        else
#endif
        if constexpr(Fast)next.act=adjust(envelope,amplitude);
        else {
#if defined(NEPTUN_A09_PREPARED) || defined(NEPTUN_A09_LINEAR_ACT)
            // Original exact prepared path.
            next.act=adjust(envelope,amplitude);
#else
            next.act=adjust(compact_math::dbfs(amplitude*amplitude),envelope,amplitude);
#endif
        }
        next.display_avg=next.avg;
        if(settings_.mode==Mode::Auto) {
            // Relative scale is not silently substituted before learning.
            next.display_avg={};
            if(next.background_ready){
                if(avg_==0)next.display_avg=compact_math::dbfs(0);
                else {
#if defined(NEPTUN_A09_FAST_INDICATION)
                    if constexpr(Fast){
                        if(settings_.avg_scale.step>=0.1&&next.avg.valid&&background_level_.valid&&
                           settings_validation::finite(next.avg.db)&&settings_validation::finite(background_level_.db)){
                            const Level relative{true,next.avg.db-background_level_.db};
                            if(indicator_audio_safe(relative,0.018))next.display_avg=relative;
                        }
                    }
#endif
                    if(!next.display_avg.valid){
#if defined(NEPTUN_A09_LOG_PAIR)
                        const auto rel=paired?pol::relative_prelogged(avg_,background_.power(),raw_log10):
                            pol::relative(avg_,background_.power());
#else
                        const auto rel=pol::relative(avg_,background_.power());
#endif
                        next.display_avg={rel.valid,rel.db};
                    }
                }
            }
        }
        if(settings_.mode==Mode::Guard){
            if constexpr(MayBeContinuous)next.comparison=reference_.compare(o,settings_.comparison);
            else next.comparison=reference_.compare_configured(o,settings_.comparison,usable_observation
#if defined(NEPTUN_A09_LOG_PAIR)
                ,paired?&raw_log10:nullptr
#endif
                );
        }
        if constexpr(MayBeContinuous){
            next.avg_bar=led(next.display_avg,settings_.avg_scale,previous_avg);
            next.act_bar=led(next.act,settings_.act_scale,previous_act);
        }else{
#if defined(NEPTUN_A09_COMMON_ENERGY)
            if constexpr(Energy){
                next.avg_bar=visual_avg_.project(next.display_avg,settings_.avg_scale);
                next.act_bar=visual_act_.project(next.act,settings_.act_scale);
            }else
#endif
            {
                if(!fast_avg)next.avg_bar=led_configured(next.display_avg,settings_.avg_scale);
                next.act_bar=led_configured(next.act,settings_.act_scale);
            }
        }
        if(settings_.audio){
            if constexpr(MayBeContinuous)next.level_tone=compact_math::tone(next.display_avg,settings_.tone_scale);
#if defined(NEPTUN_A09_COMMON_ENERGY)
            else if constexpr(Energy)next.level_tone=visual_tone_.project(next.display_avg,settings_.tone_scale,tone_endpoints_);
#endif
            else next.level_tone=compact_math::tone_configured(next.display_avg,settings_.tone_scale,tone_endpoints_);
        }
        return Publish::Accepted;
    }
public:
    // Borrow the latest fresh observation only while the serialized owner
    // holds the state. All lifecycle/age checks match snapshot().
    // Valid only after fresh_snapshot() succeeds for the same accepted
    // serialized transaction. Already computed from the validated moments.
    double accepted_envelope() const{return previous_envelope_;}
    // Same linear amplitude used to construct last_.act. Only valid with
    // a fresh snapshot of this serialized transaction.
    double accepted_activity_amplitude() const{
        if constexpr(NativeFiniteOnly)return act_;
        else return peak_.value().value;
    }
    const Snapshot* fresh_snapshot(uint64_t now_us) const {
        if(!configured_||!running_||!enabled_||!sequence_||
           now_us<end_us_||now_us-end_us_>settings_.max_age_us||
           last_.quality!=Quality::Fresh)return nullptr;
        return &last_;
    }
    Snapshot snapshot(uint64_t now_us) const {
        if(!configured_)return {};
        if(!running_)return unavailable(Quality::Stopped);
        if(!enabled_)return unavailable(Quality::Disabled);
        if(!sequence_)return unavailable(Quality::Waiting);
        if(now_us<end_us_)return unavailable(Quality::ClockFault);
        if(now_us-end_us_>settings_.max_age_us)return unavailable(Quality::Stale);
        return last_;
    }
private:
    bool indicator_audio_safe(Level level,double error)const{
        if(!settings_.audio||!level.valid||!settings_validation::finite(level.db))return true;
        const auto& t=settings_.tone_scale;
        // Preserve squelch at the approximation boundary. A narrow or
        // unusually steep tone map keeps the exact reference level.
        return std::abs(level.db-t.squelch)>error&&t.high-t.low>=20.0&&
            tone_endpoints_.high_log-tone_endpoints_.low_log<=8.0;
    }
    bool can_advance() const{return epoch_!=UINT64_MAX;}
    Snapshot unavailable(Quality q) const {
        Snapshot s{};s.quality=q;s.sequence=sequence_;s.end_us=end_us_;
        s.background_ready=background_.power()>0;s.guard_frozen=reference_.frozen();return s;
    }
    void invalidate(Quality q) {
        avg_=0;act_=0;previous_envelope_=0;
        if constexpr(!NativeFiniteOnly)peak_.missing();
        reference_.missing();
        last_=unavailable(q);
    }
    void clear_observation(){sequence_=0;end_us_=0;invalidate(Quality::Waiting);}
    Settings settings_{};
    compact_math::ToneEndpoints tone_endpoints_{};
#if defined(NEPTUN_A09_COMMON_ENERGY)
    VisualScale visual_avg_{},visual_act_{};
    VisualTone visual_tone_{};
#endif
    uint64_t epoch_{},config_generation_{},sequence_{},end_us_{};
    bool configured_{},enabled_{true},running_{},learning_{};
    double avg_{},act_{},previous_envelope_{};
    pol::AutoBackground background_{};
#if defined(NEPTUN_A09_FAST_INDICATION)
    Level background_level_{};
#endif
    pol::FrozenReference reference_{};
    struct NoContinuousPeak {};
    std::conditional_t<NativeFiniteOnly,NoContinuousPeak,pol::DisplayPeak> peak_{};
    Snapshot last_{};
};
using State=StateBase<false>;
using NativeState=StateBase<true>;
static_assert(sizeof(NativeState)<sizeof(State),"finite owner removes duplicate peak storage");

}
