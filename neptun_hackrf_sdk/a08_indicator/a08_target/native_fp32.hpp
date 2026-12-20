// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "bench_transaction.hpp"
#include "fast_numeric.hpp"
// Finite INDICATOR owner only. Original binary64 configuration ABI and
// exact validators stay at setup; no binary64 state or arithmetic in the
// measurement, policy, pulse, or result projection below.
namespace neptun_indicator::native_fp32 {
namespace fn=fast_numeric;
namespace bt=bench_transaction;
namespace ch=channel;
namespace fm=fractional_moments;
namespace w=neptun_ipc;
namespace pv=presentation;
struct Scale32 {
    float low{},inverse{};
    uint32_t segments{};
    bool prepare(const Scale& s){
        low=float(s.low);const float step=float(s.step);
        if(!std::isfinite(low)||!(step>0&&std::isfinite(step)))return false;
        inverse=1.0f/step;segments=s.segments;
        return segments&&inverse>0&&std::isfinite(inverse);
    }
    unsigned count(float db)const{return fn::led(db,low,inverse,segments);}
};
struct Config32 {
    Scale32 avg,act;
    float hold{},release{};
    float tone_high{},tone_low{},tone_inverse{},tone_log_span{},tone_max{},squelch{};
    bool prepare(const ch::Settings& s){
        if(!avg.prepare(s.avg_scale)||!act.prepare(s.act_scale))return false;
        hold=float(s.peak.hold);release=float(s.peak.release);
        if(!(hold>=0&&std::isfinite(hold)&&release>0&&std::isfinite(release)))return false;
        if(!s.audio||s.mode==ch::Mode::Guard)return true;
        tone_high=float(s.tone_scale.high);tone_low=float(s.tone_scale.low);const float low=tone_low;
        tone_max=float(s.tone_scale.max_hz);const float minimum=float(s.tone_scale.min_hz);
        squelch=float(s.tone_scale.squelch);
        const float span=tone_high-low;
        if(!(std::isfinite(span)&&span>0&&std::isfinite(squelch)&&
             minimum>=std::numeric_limits<float>::min()&&tone_max>=minimum&&std::isfinite(tone_max)))return false;
        tone_inverse=1.0f/span;
        tone_log_span=0.69314718056f*(fn::log2_positive(tone_max)-fn::log2_positive(minimum));
        return tone_inverse>0&&std::isfinite(tone_inverse)&&tone_log_span>=0&&std::isfinite(tone_log_span);
    }
    uint16_t pitch(float db)const{
        const float x=std::clamp((tone_high-db)*tone_inverse,0.0f,1.0f);
        const float hz=tone_max*fn::exp_neg(x*tone_log_span);
        return hz>=1.0f&&hz<=65535.0f?uint16_t(hz+0.5f):0;
    }
    uint16_t tone(float db)const{
        if(!std::isfinite(db)||db<squelch)return 0;
        return pitch(db);
    }
    // Use the existing ACT value before the display rounds to a whole LED.
    // SND and carrier-level squelch are unchanged; no new signal processing.
    uint16_t sound_tone(float level,float act_db,uint8_t mode)const{
        if(!mode)return tone(level);
        if(mode>2||!std::isfinite(level)||level<squelch)return 0;
        const float scaled=(act_db-act.low)*act.inverse;
        if(!(scaled>0)||!std::isfinite(scaled))return mode==2?pitch(level):0;
        const float activity=tone_low+(tone_high-tone_low)*std::min(1.0f,scaled/float(act.segments));
        const float selected=mode==1?activity:
            0.5f*std::clamp(level,tone_low,tone_high)+0.5f*activity;
        return pitch(selected);
    }
};
struct Pulse {
    float held{};
    uint64_t peak_us{},last_us{};
    bool valid{};
    void reset(){held=0;peak_us=last_us=0;valid=false;}
    float update(float excess,uint64_t now,uint64_t max_age,const Config32& c){
        if(!valid||now<last_us||now-last_us>max_age||excess>=held){
            held=excess;peak_us=now;
        }else{
            const float age=fn::u64(now-peak_us)*1e-6f,dt=fn::u64(now-last_us)*1e-6f;
            const float elapsed=std::min(dt,std::max(0.0f,age-c.hold));
            if(elapsed>0){
                held=excess+(held-excess)*fn::exp_neg(elapsed/c.release);
                if(excess==0&&held<0x1p-22f)held=0;
            }
        }
        last_us=now;valid=true;return held;
    }
};
struct Context {
    bool owned_and_authorized{};
    uint32_t applied_sample_rate{};
    Pulse* pulse{};
    const band_plan::Slice* expected_slice{};
    uint32_t moment_rate{};
    visit_average::Average* average{};
    unsigned average_depth{};
    uint8_t sound_mode{};
    bool track_rise{};
    int32_t rise_offset_hz{};
};
// Keep the original wire finite range and independent validity masks.
// Zero energy remains absent, not a fabricated finite dB reading.
inline pv::Db10 db10(float db){
    if(!std::isfinite(db))return pv::unavailable;
    const float q=db*10.0f;
    if(q<float(pv::finite_min)-0.5f||q>float(pv::finite_max)+0.5f)return pv::unavailable;
    const int32_t n=int32_t(q+(q>=0?0.5f:-0.5f));
    return n>=pv::finite_min&&n<=pv::finite_max?pv::Db10(n):pv::unavailable;
}
// The two indicators have the same wire validity and scale rules.
// Share the projection body rather than duplicating it inside measure().
#if defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline uint32_t project_bar(float level,const Scale32& scale,int16_t& db,uint32_t& count,unsigned bit){
    db=db10(level);count=0;
    if(!pv::finite(db)){db=0;return 0;}
    const auto n=scale.count(level);
    if(n>60u)return 1u<<bit;
    count=n;return (17u<<bit);
}
class State {
public:
    bool configure(const ch::Settings& s,neptun_core::Hz lo,neptun_core::Hz hi){
        return settings_validation::compact(s,lo,hi)&&apply(s);
    }
    bool configure(const settings_validation::CheckedSettings& checked,neptun_core::Hz lo,neptun_core::Hz hi){
        const auto* s=checked.get(lo,hi);return s&&apply(*s);
    }
    const ch::Settings& settings()const{return settings_;}
    // Gain reset cannot mutate the owned configuration; reuse the
    // previously validated and prepared coefficients, advance the epoch
    // and clear exactly the same observation/policy state as configure().
    void clear_rise(){prior_envelope_=-1.0f;}
    bool reset_measurement(){
        if(!configured_||epoch_==UINT64_MAX)return false;
        ++epoch_;
        sequence_=end_us_=0;zero_valid_=false;zero_=0;clear_rise();return true;
    }
    bool set_running(bool on){
        if(on&&(!configured_||(!running_&&epoch_==UINT64_MAX)))return false;
        if(running_!=on){running_=on;if(epoch_!=UINT64_MAX)++epoch_;sequence_=end_us_=0;zero_valid_=false;clear_rise();}
        return true;
    }
    ch::Ticket ticket()const{
        return configured_&&running_?ch::Ticket{settings_.profile_generation,settings_.id,epoch_}:ch::Ticket{};
    }
#if defined(__ARM_ARCH_7EM__)
    __attribute__((noipa))
#endif
    bool measure(const ch::Ticket& t,uint64_t sequence,const bt::Stamp& stamp,const fm::Block& b,
                 uint32_t rate,Context context,w::IndicatorResult& result){
        const auto current=ticket();
        if(!current.epoch||t.epoch!=current.epoch||t.id!=current.id||
           t.profile_generation!=current.profile_generation||!sequence||sequence<=sequence_||
           (sequence_&&stamp.end_us<end_us_))return false;
        const uint64_t previous_end=end_us_;
        sequence_=sequence;end_us_=stamp.end_us;
        uint64_t variance=0;
        if(!rate||!fm::variance_numerator(b,variance)||b.rail_count)return false;
        uint64_t sum=b.sum_power;uint32_t count=b.count;
        if(context.average){
            visit_average::Result a{};
            if(!context.average->push(sum,count,context.average_depth,stamp.end_us,settings_.max_age_us,a)||
               a.count<count||a.count>fm::max_count||a.power<sum||
               a.power-sum>uint64_t(a.count-count)*fm::max_power)return false;
            sum=a.power;count=a.count;
        }
        const float power=fn::mean_power(sum,count),activity=fn::variance_power(variance,b.count);
        const float excess=context.pulse?context.pulse->update(fn::pulse_excess(b.peak_power,b.count,b.sum_envelope),
                                                               stamp.end_us,settings_.max_age_us,config_):0;
        const float act_power=std::max(activity,excess*excess);
        float rise_power=0;
        if(context.track_rise){
            // The filtered, unaveraged mean envelope is already accumulated.
            // Compare one channel and one RF geometry; no extra sample pass.
            const float envelope=float(b.sum_envelope)*(0x1p-8f/float(b.count));
            if(prior_envelope_>=0 && rate==prior_rate_ && context.rise_offset_hz==prior_offset_ &&
               stamp.end_us-previous_end<=settings_.max_age_us && envelope>1.41421356f*prior_envelope_){
                const float rise=envelope-prior_envelope_;
                rise_power=rise*rise;
            }
            prior_envelope_=envelope;prior_rate_=rate;prior_offset_=context.rise_offset_hz;
        }else clear_rise();
        const float act=fn::dbfs(std::max(act_power,rise_power));
        const float absolute=fn::dbfs(power);
        // Indicator auto-zero, not a calibrated or noise-only estimate.
        // One float state, no FFT, ENBW, learning session or EXP.
        // Different RF tiles cannot share a zero; use manual scale there.
        const bool automatic=settings_.mode==ch::Mode::Auto&&
            (!context.expected_slice||(context.expected_slice->start==uint64_t(settings_.range.start)&&
                                      context.expected_slice->stop==uint64_t(settings_.range.stop)));
        float primary=absolute;
        Scale32 scale=config_.avg;
        if(automatic){
            scale.low=0.0f;
            if(power>0){
                if(!zero_valid_){zero_=absolute;zero_valid_=true;}
                else{
                    const float d=absolute-zero_;
                    if(d<0)zero_+=d*0.125f;
                    else if(d<=1.0f)zero_+=d*0.015625f;
                }
                primary=std::max(0.0f,absolute-zero_);
            }
        }
        result={};result.profile=t.profile_generation;result.channel=t.id;result.sequence=sequence;
        result.end_ticks=stamp.end_ticks;result.ticks_per_second=stamp.ticks_per_second;
        result.quality=1;result.unit=automatic?3:1;
        result.valid_mask=project_bar(primary,scale,result.primary_db10,result.primary_count,0)|
            project_bar(act,config_.act,result.secondary_db10,result.secondary_count,1);
        // In non-AUTO modes primary and absolute are identical. Copy the
        // validity bit, not the zero-filled sentinel field.
        if(automatic){
            result.absolute_db10=db10(absolute);
            if(pv::finite(result.absolute_db10))result.valid_mask|=4u;else result.absolute_db10=0;
        }else if(result.valid_mask&1u){result.absolute_db10=result.primary_db10;result.valid_mask|=4u;}
        // GUARD is an operator-set LED threshold in M0, not a second DSP mode.
        // Native GUARD does not compute or emit a variable-frequency tone.
        if(context.sound_mode<3&&settings_.audio&&settings_.mode!=ch::Mode::Guard&&(result.valid_mask&1u)&&
           (!automatic||primary>0)){
            // The visual rise must not change audio. In MUT the only log
            // is the original ACT projection above.
            const float sound_act=context.sound_mode && rise_power>act_power?fn::dbfs(act_power):act;
            result.tone_hz=config_.sound_tone(automatic?primary+config_.tone_low:primary,sound_act,context.sound_mode);
            if(result.tone_hz)result.valid_mask|=64u;
        }
        return w::result_valid(result);
    }
private:
    bool apply(const ch::Settings& s){
        if(epoch_==UINT64_MAX)return false;
        Config32 c{};
        // Reject unrepresentable custom values explicitly; never silently
        // narrow, clamp, or relax the immutable binary64 setup contract.
        if(!c.prepare(s))return false;
        config_=c;settings_=s;configured_=true;
        return reset_measurement();
    }
    ch::Settings settings_{};
    Config32 config_{};
    uint64_t epoch_{},sequence_{},end_us_{};
    float zero_{};
    float prior_envelope_{-1.0f};
    uint32_t prior_rate_{};
    int32_t prior_offset_{};
    bool configured_{},running_{},zero_valid_{};
};
// Same accepted CORE identity, physical capture status, timestamp,
// rolling-window validation and fault/no-data distinction as the finite
// reference. Only the admitted observation's numerical owner changes.
template<class Acquire,class Clock>
bool serve_accepted(w::IndicatorProducer& producer,const w::IndicatorRequest& request,
                    State& state,uint64_t& sequence,Context context,Acquire acquire,Clock clock,
                    uint16_t* tone_diagnostic=nullptr){
    if(tone_diagnostic)*tone_diagnostic=0;
    if(producer.state()!=w::State::Pending)return false;
    const auto ticket=state.ticket();
    const auto& cfg=state.settings();
    if(!context.owned_and_authorized||!context.applied_sample_rate||
       !ticket.epoch||ticket.profile_generation!=request.profile||ticket.id!=request.channel||
       cfg.range.start<0||cfg.range.stop<0||
       (context.expected_slice?context.expected_slice->start:uint64_t(cfg.range.start))!=request.start_hz||
       (context.expected_slice?context.expected_slice->stop:uint64_t(cfg.range.stop))!=request.stop_hz||
       request.start_hz<uint64_t(cfg.range.start)||request.stop_hz>uint64_t(cfg.range.stop)||
       sequence==UINT64_MAX)
        return producer.complete(w::Status::Fault,nullptr,false);
    fm::Block block{};
    const auto status=acquire(block);
    if(status==bt::Capture::Fault)return producer.complete(w::Status::Fault,nullptr,false);
    if(status==bt::Capture::NoData||status==bt::Capture::DmaError){
        state.clear_rise();
        if(context.pulse)context.pulse->reset();
        if(context.average)context.average->reset();
        return producer.complete(status==bt::Capture::NoData?w::Status::NoData:w::Status::DmaError,nullptr,true);
    }
    if(status!=bt::Capture::Complete)return producer.complete(w::Status::Fault,nullptr,false);
    const auto stamp=clock();
    if(!stamp.qualified||!stamp.ticks_per_second)return producer.complete(w::Status::Fault,nullptr,false);
    ++sequence;
    const uint32_t rate=context.moment_rate?context.moment_rate:context.applied_sample_rate;
    if(rate!=context.applied_sample_rate&&uint64_t(rate)*2!=context.applied_sample_rate)
        return producer.complete(w::Status::Fault,nullptr,false);
    w::IndicatorResult result{};
    if(!state.measure(ticket,sequence,stamp,block,rate,context,result)){
        state.clear_rise();
        if(context.pulse)context.pulse->reset();
        if(context.average)context.average->reset();
        return producer.complete(w::Status::NoData,nullptr,true);
    }
    if(!producer.complete(w::Status::Complete,&result,true))return false;
    if(tone_diagnostic)*tone_diagnostic=result.tone_hz;
    return true;
}
}
