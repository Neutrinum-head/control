// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
namespace neptun_indicator::rf_lifecycle {
// Portable adapter over the exact ReceiverModel methods. No RF ownership,
// IPC, shared memory or allocation in this component. Caller serializes
// START, RETUNE and STOP and proves physical retirement before restore.
#if defined(__ARM_ARCH_6M__)
#define NEPTUN_RF_SHARED __attribute__((noipa))
#else
#define NEPTUN_RF_SHARED
#endif
struct Gain {uint8_t lna,vga;bool amp;};
template<class Mode> struct Snapshot {
    int64_t center{};
    uint32_t rate{},bandwidth{};
    Mode mode{};
    Gain gain{};
};
template<class Model>
NEPTUN_RF_SHARED inline void save(Model& rx,Snapshot<typename Model::Mode>& out){
    out.rate=rx.sampling_rate();out.bandwidth=rx.baseband_bandwidth();
    out.mode=rx.modulation();out.center=rx.target_frequency();
    out.gain.lna=rx.lna();out.gain.vga=rx.vga();out.gain.amp=rx.rf_amp();
}
template<class Model>
NEPTUN_RF_SHARED inline void apply_gain(Model& rx,Gain g,bool force){
    if(force||rx.rf_amp()!=g.amp)rx.set_rf_amp(g.amp);
    if(force||rx.lna()!=g.lna)rx.set_lna(g.lna);
    if(force||rx.vga()!=g.vga)rx.set_vga(g.vga);
}
template<class Model>
NEPTUN_RF_SHARED inline void apply_base(Model& rx,typename Model::Mode mode,uint32_t rate,uint32_t bandwidth){
    rx.set_modulation(mode);rx.set_sampling_rate(rate);rx.set_baseband_bandwidth(bandwidth);
}
template<class Model>
NEPTUN_RF_SHARED inline bool frequency_matches(Model& rx,uint64_t center,uint32_t rate){
    return uint64_t(rx.target_frequency())==center&&rx.sampling_rate()==rate;
}
template<class Model>
NEPTUN_RF_SHARED inline bool matches(Model& rx,uint64_t center,uint32_t rate,Gain g){
    return frequency_matches(rx,center,rate)&&rx.rf_amp()==g.amp&&rx.lna()==g.lna&&rx.vga()==g.vga;
}
template<class Model>
inline void start(Model& rx,const Snapshot<typename Model::Mode>& prior){
    apply_base(rx,Model::Mode::SpectrumAnalysis,20000000,12000000);
    Gain g=prior.gain;g.amp=false;apply_gain(rx,g,true);
    rx.set_hidden_offset(0);rx.enable();
}
template<class Model>
inline void restore(Model& rx,const Snapshot<typename Model::Mode>& prior){
    rx.disable();rx.set_target_frequency(prior.center);
    apply_base(rx,prior.mode,prior.rate,prior.bandwidth);
    apply_gain(rx,prior.gain,true);
}
template<class Model>
inline bool retune(Model& rx,uint64_t center,uint32_t rate,Gain g){
    if(rx.sampling_rate()!=rate)rx.set_sampling_rate(rate);
    apply_gain(rx,g,false);
    if(uint64_t(rx.target_frequency())!=center)rx.set_target_frequency(center);
    return frequency_matches(rx,center,rate);
}
#if !defined(NEPTUN_RF_CAL_ROLE)
// Pinned PRALINE ReceiverModel::set_sampling_rate updates tuning itself.
// Stage exactly the two logical center updates of set_target_frequency,
// then invoke the existing stock method to apply Fs and the final center together.
template<class Model,class Stage,class Fast>
inline void retune_once(Model& rx,uint64_t center,uint32_t rate,Gain gain,Stage stage,Fast fast){
    const bool changed_rate=rx.sampling_rate()!=rate;
    const bool changed_center=uint64_t(rx.target_frequency())!=center;
    if(changed_rate&&changed_center){
        stage(center);
        // Keep the previous rate-specific fast policy, not a new settle limit.
        if(rate==20000000u)fast(true);
        rx.set_sampling_rate(rate);
        if(rate==20000000u)fast(false);
    }else if(changed_rate)rx.set_sampling_rate(rate);
    apply_gain(rx,gain,false);
    if(uint64_t(rx.target_frequency())!=center){
        if(rate==20000000u)fast(true);
        rx.set_target_frequency(center);
        if(rate==20000000u)fast(false);
    }
}
#endif
#undef NEPTUN_RF_SHARED
}
