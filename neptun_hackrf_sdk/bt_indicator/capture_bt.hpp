// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ble_sync.hpp"
#include "mod_view.hpp"
#include <cstddef>
#include <cstdint>
namespace neptun { namespace bt {
constexpr unsigned raw_samples=2048;
constexpr unsigned taps=63;
constexpr int16_t fir[taps]={-10,-20,-30,-38,-42,-39,-26,0,39,87,136,176,193,174,111,0,-150,-322,-487,-610,-652,-579,-365,0,508,1131,1821,2517,3153,3663,3993,4104,3993,3663,3153,2517,1821,1131,508,0,-365,-579,-652,-610,-487,-322,-150,0,111,174,193,176,136,87,39,0,-26,-39,-42,-38,-30,-20,-10};
constexpr bool legacy_fir_safe() noexcept {
    if(!(taps&1u))return false;
    int64_t abs_sum=0;
    for(unsigned k=0;k<taps;++k){
        if(fir[k]!=fir[taps-1u-k])return false;
        abs_sum+=fir[k]<0?-int64_t(fir[k]):int64_t(fir[k]);
    }
    return abs_sum*128<=INT32_MAX;
}
static_assert(legacy_fir_safe(),"legacy FIR symmetry and signed accumulator bounds");
struct CaptureLevel {
    uint32_t hits=0, sum=0, peak=0;
    bool clipped=false;
    uint16_t rf_peak=0;
    uint32_t avg_q8=0,act_q8=0;
    uint32_t valid_samples=0,power_sum=0;
    uint16_t rail_pairs=0;
};
// Rounded Q4 envelope from INDICATOR A08.3 block_moments.hpp
// pin 389e91d4d4895c1d439ab9d81428ea469cc34116, blob 902fc4271c2945ee9d28caeab91a186ec9f093f3.
inline uint32_t envelope_q4(uint32_t p) noexcept {
    const uint32_t original=p<<8;
    uint32_t n=original,root=0,bit=1u<<22;
    while(bit>n)bit>>=2;
    while(bit){
        if(n>=root+bit){n-=root+bit;root=(root>>1)+bit;}
        else root>>=1;
        bit>>=2;
    }
    return root+uint32_t(original-root*root>root);
}
inline int32_t round_q15(int32_t x) noexcept {
    return x>=0?(x+16384)/32768:-((-x+16384)/32768);
}
// Shared bounded measurement state. Window boundaries remain a filter-path policy.
// Optional laboratory observer; no changes to legacy measurement semantics.
struct NoCaptureObserver {
    void sample(uint16_t) noexcept {}
    void window(unsigned,uint32_t,uint32_t) noexcept {}
};
template<class Observer=NoCaptureObserver>
struct CaptureAccumulatorT {
    BleSync& detector;
    Observer* observer;
    CaptureLevel out{};
    uint32_t total=0,env_sum=0,env2_sum=0,rf_sum=0;
    unsigned count=0,window_count=0,rf_count=0;
    explicit CaptureAccumulatorT(BleSync& d,Observer* o=nullptr) noexcept:detector(d),observer(o){detector.configure(4000000u,4u);}
    bool push(int32_t i,int32_t q) noexcept {
        if(i<=-128||i>=127||q<=-128||q>=127)return false;
        const uint32_t power=static_cast<uint32_t>(i*i+q*q);
        const uint32_t env=envelope_q4(power);
        ++count;++window_count;total+=power;env_sum+=env;env2_sum+=env*env;
        if(observer)observer->sample(uint16_t(env));
        rf_sum+=power;
        if(++rf_count==16u){
            const uint32_t mean=(rf_sum+8u)/16u;
            if(mean>out.rf_peak)out.rf_peak=static_cast<uint16_t>(mean);
            rf_sum=0;rf_count=0;
        }
        SyncLevel level{};
        if(detector.push_power({static_cast<int8_t>(i),static_cast<int8_t>(q)},power,level)){
            ++out.hits;out.sum+=level.sum;
            if(level.sum>out.peak)out.peak=level.sum;
        }
        return true;
    }
    void finish_window() noexcept {
        if(!window_count)return;
        const uint64_t denom=uint64_t(window_count)*window_count;
        const uint64_t var=uint64_t(window_count)*env2_sum-uint64_t(env_sum)*env_sum;
        const auto act=static_cast<uint32_t>((var+denom/2u)/denom);
        if(act>out.act_q8)out.act_q8=act;
        // The observer receives the already calculated moments before reset.
        if(observer)observer->window(window_count,env_sum,env2_sum);
        window_count=0;env_sum=0;env2_sum=0;
    }
    CaptureLevel finish() noexcept {
        finish_window();
        out.valid_samples=count;out.power_sum=total;
        if(count)out.avg_q8=static_cast<uint32_t>((uint64_t(total)*256u+count/2u)/count);
        return out;
    }
};
using CaptureAccumulator=CaptureAccumulatorT<>;
static_assert(uint64_t(398u)*2896u*2896u<=UINT32_MAX,"moment bounds");
static_assert(uint64_t(raw_samples)*32768u<=UINT32_MAX,"total power bounds");
inline CaptureLevel clipped_capture(unsigned rails=0) noexcept {
    CaptureLevel out{};out.clipped=true;out.rail_pairs=uint16_t(rails);return out;
}
// Count pairs with either component at a digital rail; filtered clipping is distinct.
template<class Sample>
unsigned raw_scan(Sample sample,neptun_mod::Accumulator* mod,unsigned mode) noexcept {
    unsigned rails=0,peak=0;const bool automatic=mod&&mode==1u;
    if(mod)mod->zoom=neptun_mod::choose_zoom(mode,0);
    for(unsigned n=0;n<raw_samples;++n){
        const IQ8 x=sample(n);
        if(x.i==-128||x.i==127||x.q==-128||x.q==127)++rails;
        if(automatic){
            const unsigned i=unsigned(x.i<0?-int(x.i):x.i),q=unsigned(x.q<0?-int(x.q):x.q);
            if(i>peak)peak=i;
            if(q>peak)peak=q;
        }else if(mod&&!rails){
            const uint32_t p=uint32_t(int32_t(x.i)*x.i+int32_t(x.q)*x.q);mod->push(x.i,x.q,p,envelope_q4(p));
        }
    }
    if(automatic&&!rails){
        mod->zoom=neptun_mod::choose_zoom(mode,peak);
        for(unsigned n=0;n<raw_samples;++n){
            const IQ8 x=sample(n);const uint32_t p=uint32_t(int32_t(x.i)*x.i+int32_t(x.q)*x.q);
            mod->push(x.i,x.q,p,envelope_q4(p));
        }
    }
    return rails;
}
// Keep the qualified 20 MS/s filter and its exact window geometry.
template<class Sample,class Observer=NoCaptureObserver>
CaptureLevel capture_level(BleSync& detector, Sample sample,neptun_mod::Accumulator* mod=nullptr,unsigned scale_mode=0,Observer* observer=nullptr) noexcept {
    CaptureAccumulatorT<Observer> a{detector,observer};
    const unsigned rails=raw_scan(sample,mod,scale_mode);if(rails)return clipped_capture(rails);
    constexpr unsigned filtered_count=(raw_samples-taps)/5u+1u;
    static_assert(filtered_count==398u,"legacy geometry");
    for(unsigned n=taps-1;n<raw_samples;n+=5){
        constexpr unsigned mid=taps/2u;
        const IQ8 c=sample(n-mid);
        int32_t i=int32_t(c.i)*fir[mid],q=int32_t(c.q)*fir[mid];
        for(unsigned k=0;k<mid;++k){
            const IQ8 x=sample(n-k),y=sample(n-(taps-1u)+k);
            i+=(int32_t(x.i)+y.i)*fir[k];
            q+=(int32_t(x.q)+y.q)*fir[k];
        }
        if(!a.push(round_q15(i),round_q15(q)))return clipped_capture();
    }
    return a.finish();
}
// Native 4 MS/s input, same F8 filter and six ACT windows.
template<class Sample,class Observer=NoCaptureObserver>
CaptureLevel capture_level_fpga(BleSync& detector,Sample sample,neptun_mod::Accumulator* mod=nullptr,unsigned scale_mode=0,Observer* observer=nullptr) noexcept {
    constexpr int16_t half[8]={110,-154,-202,1138,-852,-3041,9172,20426};
    constexpr unsigned width=339,blocks=6;
    static_assert(width*blocks==raw_samples-14,"native geometry");
    CaptureAccumulatorT<Observer> a{detector,observer};
    const unsigned rails=raw_scan(sample,mod,scale_mode);if(rails)return clipped_capture(rails);
    for(unsigned block=0;block<blocks;++block){
        for(unsigned j=0;j<width;++j){
            const unsigned n=14+block*width+j;
            const IQ8 c=sample(n-7);
            int32_t i=int32_t(c.i)*half[7],q=int32_t(c.q)*half[7];
            for(unsigned k=0;k<7;++k){
                const IQ8 x=sample(n-k),y=sample(n-14+k);
                i+=(int32_t(x.i)+y.i)*half[k];
                q+=(int32_t(x.q)+y.q)*half[k];
            }
            if(!a.push(round_q15(i),round_q15(q)))return clipped_capture();
        }
        a.finish_window();
    }
    return a.finish();
}
}} // namespace neptun::bt
