// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// F12 development reference. Pure lab envelope analysis; no SDK or hardware IO.
// Caller owns the upstream sample clock, filter warmup, RF context and quality.
// The already computed Q4 envelope is consumed once; no second sqrt/power pass.
#include <stdint.h>
namespace neptun::f12 {
constexpr uint16_t max_envelope=2896;
constexpr unsigned max_block=2048, scope_bins=64;
struct Context {
    uint32_t epoch=0, fs=0;
    uint16_t low=0, high=0;
    uint8_t period_spread_pct=0;
    bool valid() const {
        return epoch && fs && low<high && high<=max_envelope && period_spread_pct<=100;
    }
    bool same(const Context& b) const {
        return epoch==b.epoch && fs==b.fs && low==b.low && high==b.high && period_spread_pct==b.period_spread_pct;
    }
};
struct Timing {
    uint64_t width_sum=0, period_sum=0;
    uint32_t period_min=0, period_max=0;
    uint16_t widths=0, periods=0; // explicit 65535-event bounded statistics
    bool saturated=false;
    bool width_valid() const { return widths && !saturated; }
    bool period_valid(unsigned tolerance_pct) const {
        // At least three COMPLETE pulses; tolerance is caller policy, not calibrated here.
        return !saturated && periods>=2 && tolerance_pct<=100 &&
            uint64_t(period_max-period_min)*periods*100u<=period_sum*tolerance_pct;
    }
};
struct Bin { uint16_t lo=0,hi=0; };
struct Snapshot {
    Context context{};
    uint64_t first=0;
    uint16_t count=0,bins=0;
    Timing timing{};
    Bin trace[scope_bins]{};
};
class TimeScope {
    Snapshot pending_{};
    Context last_{};
    uint64_t next_=0, rise_=0, previous_rise_=0;
    Timing timing_{};
    unsigned used_=0, bin_=0, bin_end_=0;
    bool active_=false, contiguous_=false, known_low_=false, high_=false, previous_=false;
    void reset_timing() {
        timing_={};known_low_=high_=previous_=false;rise_=previous_rise_=0;
    }
    void add_complete(uint64_t end) {
        const uint64_t width=end-rise_;
        constexpr uint32_t limit=65535;
        if(!width || width>UINT32_MAX || timing_.widths>=limit){timing_.saturated=true;return;}
        ++timing_.widths;timing_.width_sum+=width;
        if(previous_){
            const uint64_t p=rise_-previous_rise_;
            if(!p || p>UINT32_MAX || timing_.periods>=limit){timing_.saturated=true;return;}
            const uint32_t v=uint32_t(p);
            if(!timing_.periods||v<timing_.period_min)timing_.period_min=v;
            if(v>timing_.period_max)timing_.period_max=v;
            ++timing_.periods;timing_.period_sum+=v;
        }
        previous_=true;previous_rise_=rise_;
    }
public:
    void gap(){active_=false;contiguous_=false;reset_timing();}
    bool begin(const Context& c,uint64_t first,unsigned count){
        if(active_||!c.valid()||!count||count>max_block||first>UINT64_MAX-count){gap();return false;}
        if(!contiguous_||!last_.same(c)||first!=next_)reset_timing();
        // Initialize the owned snapshot in place. Avoid a full temporary
        // Snapshot on the target stack; clear unused bins as well.
        pending_.context=c;pending_.first=first;pending_.count=uint16_t(count);
        pending_.bins=uint16_t(count<scope_bins?count:scope_bins);
        pending_.timing={};
        for(unsigned j=0;j<scope_bins;++j)pending_.trace[j]={uint16_t(j<pending_.bins?max_envelope:0),0};
        used_=bin_=0;bin_end_=count/pending_.bins;active_=true;
        return true;
    }
    bool push(uint16_t a){
        if(!active_||used_>=pending_.count||a>max_envelope){gap();return false;}
        // Min/max buckets preserve a narrow pulse instead of averaging it away.
        auto& b=pending_.trace[bin_];if(a<b.lo)b.lo=a;if(a>b.hi)b.hi=a;
        if(high_){
            if(a<=pending_.context.low){add_complete(pending_.first+used_);high_=false;known_low_=true;}
        }else if(a<=pending_.context.low){known_low_=true;}
        else if(known_low_&&a>=pending_.context.high){rise_=pending_.first+used_;high_=true;}
        ++used_;
        if(used_==bin_end_&&used_<pending_.count){++bin_;bin_end_=(bin_+1u)*pending_.count/pending_.bins;}
        return true;
    }
    bool finish(Snapshot& out){
        if(!active_||used_!=pending_.count){gap();return false;}
        pending_.timing=timing_;out=pending_;last_=pending_.context;
        next_=pending_.first+pending_.count;active_=false;contiguous_=true;
        return true;
    }
};
// Projection of EXISTING moments, not a duplicate accumulator. Units are Q8
// power derived from rounded Q4 envelope, not calibrated dBm or RF DC offset.
struct Components { uint32_t dc_q8=0,ac_q8=0; };
inline bool project_moments(uint32_t n,uint32_t sum_a,uint64_t sum_a2,Components& out){
    if(!n||n>max_block||sum_a>uint64_t(n)*max_envelope||sum_a2>uint64_t(sum_a)*max_envelope||sum_a2>uint64_t(sum_a)*sum_a||sum_a2<sum_a)return false;
    const uint64_t den=uint64_t(n)*n,dc=uint64_t(sum_a)*sum_a,total=uint64_t(n)*sum_a2;
    if(total<dc)return false;
    out={uint32_t((dc+den/2)/den),uint32_t((total-dc+den/2)/den)};return true;
}
static_assert(sizeof(Snapshot)<=320,"bounded reference snapshot");
static_assert(sizeof(TimeScope)<=448,"bounded reference state");
} // namespace neptun::f12
