// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "adaptive_noise.hpp"
#include "band_plan.hpp"
#include "gain_step.hpp"
namespace neptun_indicator::rf_observation {
// This key describes the actual RF/DSP configuration, not the preferred one.
struct Context {
    uint64_t center{};
    uint32_t rate{},width{},response_id{};
    int16_t enbw_db10{};
    uint8_t lna{},vga{},amp{},dc{};
};
inline bool valid(const Context& c){
    return c.center<=band_plan::max_hz&&(c.rate==5000000||c.rate==10000000||c.rate==20000000)&&
        c.width&&c.width<=c.rate/2&&c.response_id&&c.enbw_db10>=0&&c.enbw_db10<=900&&
        c.lna<=40&&c.lna%8==0&&c.vga<=62&&c.vga%2==0&&c.amp<=1&&c.dc<=2;
}
inline bool same(const Context& a,const Context& b){
    return a.center==b.center&&a.rate==b.rate&&a.width==b.width&&a.response_id==b.response_id&&
        a.enbw_db10==b.enbw_db10&&a.lna==b.lna&&a.vga==b.vga&&a.amp==b.amp&&a.dc==b.dc;
}
struct Observation {
    Context context;
    uint64_t epoch{},sequence{};
    uint16_t rails{};
    bool fresh{};
};
inline bool usable(const Observation& o){return o.fresh&&o.epoch&&o.sequence&&!o.rails&&valid(o.context);}
inline bool same_capture(const Observation& a,const Observation& b){
    return usable(a)&&usable(b)&&a.epoch==b.epoch&&a.sequence==b.sequence&&same(a.context,b.context);
}
struct Calibration {
    Context context;
    int16_t density_db10{};
    bool terminated{},complete{};
};
inline bool matches(const Calibration& c,const Observation& o){
    return c.terminated&&c.complete&&adaptive_noise::density_valid(c.density_db10)&&usable(o)&&same(c.context,o.context);
}
// A measured gain difference is admissible only for matching geometry,
// response, RF amp and offset policy; LNA/VGA may differ. This is not
// derived from the terminated noise level or nominal amplifier gain.
struct GainTransfer {
    Context from,to;
    int16_t measured_delta_db10{};
    bool qualified{};
};
inline bool apply(const GainTransfer& g,const Observation& before,const Observation& after,int16_t db,int16_t& corrected){
    if(!g.qualified||!usable(before)||!usable(after)||!same(g.from,before.context)||!same(g.to,after.context)||
       before.epoch!=after.epoch||before.sequence>=after.sequence||db<-1600||db>31)return false;
    const auto& a=g.from;const auto& b=g.to;
    if(a.center!=b.center||a.rate!=b.rate||a.width!=b.width||a.response_id!=b.response_id||
       a.enbw_db10!=b.enbw_db10||a.amp!=b.amp||a.dc!=b.dc||
       g.measured_delta_db10<-1020||g.measured_delta_db10>1020)return false;
    corrected=int16_t(int(db)-g.measured_delta_db10);return true;
}
inline bool relative(const Observation& signal,const Observation& reference,adaptive_noise::Estimate floor,int16_t total,int16_t& out){
    return same_capture(signal,reference)&&adaptive_noise::excess(floor,total,signal.context.enbw_db10,out);
}
}
