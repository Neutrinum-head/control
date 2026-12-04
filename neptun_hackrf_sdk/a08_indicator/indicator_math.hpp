// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// A08 host reference model. Synthetic/authorized laboratory data only.
// No RF, UI, DMA, heap, persistent storage or SDK imports.
#include <cstdint>
#include <cstddef>
#include <cmath>
#include <limits>
#include <algorithm>

namespace neptun_indicator {
constexpr double full_scale_power = 128.0 * 128.0;
constexpr uint32_t c8_max_power = 32768;
struct IQ8 { int8_t i, q; };
struct Moments {
    uint64_t count{}, sum_power{}, rail_count{};
    double sum_envelope{};
    uint32_t peak_power{};
};
inline uint32_t power(IQ8 s) {
    const int32_t i=s.i, q=s.q;
    return uint32_t(i*i+q*q);
}
inline bool valid(const Moments& m) {
    if (!m.count || m.count>std::numeric_limits<uint64_t>::max()/c8_max_power ||
        m.sum_power>m.count*c8_max_power || m.rail_count>m.count ||
        m.peak_power>c8_max_power || m.peak_power>m.sum_power ||
        !std::isfinite(m.sum_envelope) || m.sum_envelope<0) return false;
    const double mean=double(m.sum_power)/double(m.count);
    const double a=m.sum_envelope/double(m.count);
    // Cauchy-Schwarz and peak bounds; tolerance only for floating roundoff.
    const double tol=1e-9*std::max<double>(1.0,mean);
    return mean<=double(m.peak_power) && a*a<=mean+tol &&
        (mean==0 ? a==0 : a>0 && mean<=a*std::sqrt(double(m.peak_power))+tol);
}
inline bool accumulate(const IQ8* samples, size_t n, Moments& out) {
    if (!samples || !n || uint64_t(n)>std::numeric_limits<uint64_t>::max()/c8_max_power) return false;
    Moments m{};
    for (size_t k=0;k<n;++k) {
        const auto s=samples[k]; const auto p=power(s);
        m.sum_power+=p; m.sum_envelope+=std::sqrt(double(p));
        m.peak_power=std::max(m.peak_power,p);
        if (s.i==-128 || s.i==127 || s.q==-128 || s.q==127) ++m.rail_count;
    }
    m.count=n;
    if (!valid(m)) return false;
    out=m; return true;
}
inline bool merge(const Moments& a, const Moments& b, Moments& out) {
    if (!valid(a)||!valid(b)||a.count>std::numeric_limits<uint64_t>::max()/c8_max_power-b.count) return false;
    Moments m{a.count+b.count,a.sum_power+b.sum_power,a.rail_count+b.rail_count,
        a.sum_envelope+b.sum_envelope,std::max(a.peak_power,b.peak_power)};
    if (!valid(m)) return false;
    out=m; return true;
}
struct Level { bool valid{}; double db{}; }; // zero power: valid, -infinity
inline Level dbfs(double p) {
    if (!std::isfinite(p)||p<0) return {};
    return {true,p==0 ? -std::numeric_limits<double>::infinity() : 10*std::log10(p/full_scale_power)};
}
struct Block {
    Moments moments{};
    double seconds{}; // observed duration, not wall-clock revisit interval
    uint64_t generation{};
    bool contiguous{}; // no missing samples since preceding block
};
struct Stats {
    double mean_power{}, rms{}, envelope_mean{}, envelope_sd{}, peak_power{};
    bool rail_hit{};
};
inline bool stats(const Moments& m, Stats& out) {
    if (!valid(m)) return false;
    const double p=double(m.sum_power)/double(m.count);
    const double a=m.sum_envelope/double(m.count);
    out={p,std::sqrt(p),a,std::sqrt(std::max<double>(0.0,p-a*a)),double(m.peak_power),m.rail_count!=0};
    return true;
}
struct Response { double attack{},release{}; };
inline bool valid(Response r) {
    return std::isfinite(r.attack)&&std::isfinite(r.release)&&r.attack>0&&r.release>0;
}
inline double follow(double previous,double value,double dt,Response r) {
    const double tau=value>previous?r.attack:r.release;
    return previous+(value-previous)*(-std::expm1(-dt/tau));
}
struct Config {
    Response avg{0.150,0.400};
    Response act{0.010,0.100};
};
struct Metrics {
    bool valid{}, rail_hit{}, continuous{};
    uint64_t generation{};
    double avg_power{}, act_amplitude{}, raw_power{}, rms{};
    Level avg_dbfs{}, act_dbfs{};
};
class Meter {
public:
    void reset() { *this=Meter{}; }
    void missing() { current.valid=false; current.avg_dbfs.valid=false; current.act_dbfs.valid=false; }
    const Metrics& value() const { return current; }
    bool accept(const Block& b,const Config& cfg) {
        Stats s{};
        if (!b.generation || !std::isfinite(b.seconds)||b.seconds<=0||
            !valid(cfg.avg)||!valid(cfg.act)||!stats(b.moments,s)) return false;
        const bool continuous=current.valid&&b.contiguous&&current.generation==b.generation;
        // Reference ACT: envelope standard deviation within block and inter-block
        // envelope change; no claim about modulation type. Block cadence matters.
        const double act=std::max(s.envelope_sd,continuous?std::abs(s.envelope_mean-previous_envelope):0.0);
        const double avg=continuous?follow(current.avg_power,s.mean_power,b.seconds,cfg.avg):s.mean_power;
        const double filtered=continuous?follow(current.act_amplitude,act,b.seconds,cfg.act):act;
        current={true,s.rail_hit,continuous,b.generation,avg,filtered,s.mean_power,s.rms,
            dbfs(avg),dbfs(filtered*filtered)};
        previous_envelope=s.envelope_mean;
        return true;
    }
private:
    Metrics current{};
    double previous_envelope{};
};
// User-selected known background observations only. This is a reference
// statistic, not an automatic RF classification/noise-floor estimator.
class Reference {
public:
    void reset(){ *this=Reference{}; }
    bool learn(const Block& b) {
        Stats s{};
        if (frozen_||!b.generation||!std::isfinite(b.seconds)||b.seconds<=0||
            !stats(b.moments,s)||s.rail_hit) return false;
        if (generation_ && generation_!=b.generation) return false;
        if (count_>std::numeric_limits<uint64_t>::max()-b.moments.count) return false;
        const uint64_t n=count_+b.moments.count;
        mean_ += (s.mean_power-mean_)*(double(b.moments.count)/double(n));
        count_=n;generation_=b.generation;return true;
    }
    bool freeze() { if (!count_||mean_<=0) return false; frozen_=true;return true; }
    bool frozen() const {return frozen_;}
    uint64_t generation() const {return generation_;}
    uint64_t samples() const {return count_;}
    double mean_power() const {return mean_;}
private:
    uint64_t generation_{},count_{};
    double mean_{};
    bool frozen_{};
};
struct Delta { bool valid{}; double db{}; };
inline Delta relative(Level measured,const Reference& ref,uint64_t generation,bool require_frozen) {
    if (!measured.valid||std::isnan(measured.db)||measured.db==std::numeric_limits<double>::infinity()||
        !generation||generation!=ref.generation()||!ref.samples()||
        ref.mean_power()<=0||(require_frozen&&!ref.frozen())) return {};
    return {true,measured.db-dbfs(ref.mean_power()).db};
}
// A display/threshold comparator on reference measurements, not a device detector.
struct BandComparison { bool valid{},outside{}; };
inline BandComparison compare(Delta d,double threshold,double hysteresis,bool previous) {
    if (!d.valid||std::isnan(d.db)||!std::isfinite(threshold)||threshold<=0||
        !std::isfinite(hysteresis)||hysteresis<0||hysteresis>=threshold) return {};
    const double magnitude=std::abs(d.db);
    return {true,previous?magnitude>threshold-hysteresis:magnitude>=threshold};
}
struct Scale { double low{},step{1},hysteresis{0.5}; uint32_t segments{60}; };
inline bool valid(Scale s) {
    return s.segments&&std::isfinite(s.low)&&std::isfinite(s.step)&&s.step>0&&
        std::isfinite(s.hysteresis)&&s.hysteresis>=0&&s.hysteresis<=1&&
        std::isfinite(s.low+s.step*double(s.segments));
}
struct Bar { bool valid{}; uint32_t lit{}; };
inline Bar led(Level l,Scale s,Bar previous={}) {
    if (!l.valid||std::isnan(l.db)||l.db==std::numeric_limits<double>::infinity()||!valid(s)) return {};
    const double x=std::clamp<double>((l.db-s.low)/s.step,0.0,double(s.segments));
    if (!previous.valid||previous.lit>s.segments)
        return {true,uint32_t(std::floor(x+0.5))};
    // Full hysteresis width h in LED units centered on each half-step.
    const double half=s.hysteresis*0.5;
    const double old=previous.lit;
    if (x>=old+0.5+half) return {true,uint32_t(std::floor(x+0.5-half))};
    if (x<old-0.5-half) return {true,uint32_t(std::floor(x+0.5+half))};
    return previous;
}
struct ToneConfig {double low{},high{},min_hz{300},max_hz{2500},squelch{};};
struct Tone {bool audible{};double hz{};};
inline Tone tone(Level l,ToneConfig c) {
    if (!l.valid||!std::isfinite(l.db)||!std::isfinite(c.low)||!std::isfinite(c.high)||
        c.high<=c.low||!std::isfinite(c.high-c.low)||!std::isfinite(c.min_hz)||
        !std::isfinite(c.max_hz)||c.min_hz<=0||c.max_hz<c.min_hz||
        !std::isfinite(c.squelch)||l.db<c.squelch) return {};
    const double x=std::clamp<double>((l.db-c.low)/(c.high-c.low),0.0,1.0);
    return {true,std::exp((1-x)*std::log(c.min_hz)+x*std::log(c.max_hz))};
}
} // namespace neptun_indicator
