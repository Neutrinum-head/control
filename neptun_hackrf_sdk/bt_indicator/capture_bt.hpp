// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ble_sync.hpp"
#include <cstddef>
#include <cstdint>
namespace neptun { namespace bt {
constexpr unsigned raw_samples=2048;
constexpr unsigned taps=63;
constexpr int16_t fir[taps]={-10,-20,-30,-38,-42,-39,-26,0,39,87,136,176,193,174,111,0,-150,-322,-487,-610,-652,-579,-365,0,508,1131,1821,2517,3153,3663,3993,4104,3993,3663,3153,2517,1821,1131,508,0,-365,-579,-652,-610,-487,-322,-150,0,111,174,193,176,136,87,39,0,-26,-39,-42,-38,-30,-20,-10};
struct CaptureLevel {
    uint32_t hits=0, sum=0, peak=0;
    bool clipped=false;
    uint16_t rf_peak=0;
    uint32_t avg_q8=0,act_q8=0;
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
// A complete owned, contiguous snapshot at 20 MS/s, tuned to the channel.
// Only filtered, decimated samples are passed to the 4 MS/s detector.
// Edge samples and all discontinuities are discarded, no cross-capture joins.
template<class Sample>
CaptureLevel capture_level(BleSync& detector, Sample sample) noexcept {
    CaptureLevel out{};
    // Provisional IQ quantization floor, not an RF sensitivity specification.
    detector.configure(4000000u,4u);
    for(unsigned n=0;n<raw_samples;++n){
        const IQ8 x=sample(n);
        if(x.i==-128||x.i==127||x.q==-128||x.q==127){
            out.clipped=true;return out;
        }
    }
    SyncLevel level{};
    uint32_t rf_sum=0;
    unsigned rf_count=0;
    uint32_t count=0,sum_power=0,sum_env=0,sum_env2=0;
    constexpr unsigned filtered_count=(raw_samples-taps)/5u+1u;
    static_assert(filtered_count==398u&&uint64_t(filtered_count)*2896u*2896u<=UINT32_MAX,"moment bounds");
    for(unsigned n=taps-1;n<raw_samples;n+=5){
        int32_t i=0,q=0;
        for(unsigned k=0;k<taps;++k){
            const IQ8 x=sample(n-k);
            i+=int32_t(x.i)*fir[k];q+=int32_t(x.q)*fir[k];
        }
        i=round_q15(i);q=round_q15(q);
        if(i<=-128||i>=127||q<=-128||q>=127){
            out={};out.clipped=true;return out;
        }
        const uint32_t power=static_cast<uint32_t>(i*i+q*q);
        const uint32_t env=envelope_q4(power);
        ++count;sum_power+=power;sum_env+=env;sum_env2+=env*env;
        rf_sum+=power;
        if(++rf_count==16u){
            const uint32_t mean=(rf_sum+8u)/16u;
            if(mean>out.rf_peak)out.rf_peak=static_cast<uint16_t>(mean);
            rf_sum=0;rf_count=0;
        }
        if(detector.push({static_cast<int8_t>(i),static_cast<int8_t>(q)},level)){
            ++out.hits;out.sum+=level.sum;
            if(level.sum>out.peak)out.peak=level.sum;
        }
    }
    const uint64_t denom=uint64_t(count)*count;
    const uint64_t var=uint64_t(count)*sum_env2-uint64_t(sum_env)*sum_env;
    out.avg_q8=static_cast<uint32_t>((uint64_t(sum_power)*256u+count/2u)/count);
    out.act_q8=static_cast<uint32_t>((var+denom/2u)/denom);
    return out;
}
// Native 4 MS/s C8 input: hardware has already decimated the stream.
// Short unity-gain channel filter retains the nominal 1.25 MHz cutoff.
// Six equal contiguous windows keep ACT responsive instead of diluting it
// over the complete, longer snapshot. No cross-capture history.
template<class Sample>
CaptureLevel capture_level_fpga(BleSync& detector,Sample sample) noexcept {
    constexpr int16_t half[8]={110,-154,-202,1138,-852,-3041,9172,20426};
    constexpr unsigned width=339,blocks=6;
    static_assert(width*blocks==raw_samples-14,"native geometry");
    static_assert(uint64_t(width)*2896u*2896u<=UINT32_MAX,"moment bounds");
    CaptureLevel out{};
    detector.configure(4000000u,4u);
    for(unsigned n=0;n<raw_samples;++n){
        const IQ8 x=sample(n);
        if(x.i==-128||x.i==127||x.q==-128||x.q==127){out.clipped=true;return out;}
    }
    SyncLevel level{};
    uint32_t total=0,rf_sum=0;
    unsigned rf_count=0;
    for(unsigned block=0;block<blocks;++block){
        uint32_t env_sum=0,env2_sum=0;
        for(unsigned j=0;j<width;++j){
            const unsigned n=14+block*width+j;
            const IQ8 c=sample(n-7);
            int32_t i=int32_t(c.i)*half[7],q=int32_t(c.q)*half[7];
            for(unsigned k=0;k<7;++k){
                const IQ8 a=sample(n-k),b=sample(n-14+k);
                i+=(int32_t(a.i)+b.i)*half[k];
                q+=(int32_t(a.q)+b.q)*half[k];
            }
            i=round_q15(i);q=round_q15(q);
            if(i<=-128||i>=127||q<=-128||q>=127){out={};out.clipped=true;return out;}
            const uint32_t power=static_cast<uint32_t>(i*i+q*q);
            const uint32_t env=envelope_q4(power);
            total+=power;env_sum+=env;env2_sum+=env*env;
            rf_sum+=power;
            if(++rf_count==16u){
                const uint32_t mean=(rf_sum+8u)/16u;
                if(mean>out.rf_peak)out.rf_peak=static_cast<uint16_t>(mean);
                rf_sum=0;rf_count=0;
            }
            if(detector.push({static_cast<int8_t>(i),static_cast<int8_t>(q)},level)){
                ++out.hits;out.sum+=level.sum;
                if(level.sum>out.peak)out.peak=level.sum;
            }
        }
        constexpr uint64_t denom=uint64_t(width)*width;
        const uint64_t var=uint64_t(width)*env2_sum-uint64_t(env_sum)*env_sum;
        const auto act=static_cast<uint32_t>((var+denom/2u)/denom);
        if(act>out.act_q8)out.act_q8=act;
    }
    constexpr unsigned count=width*blocks;
    out.avg_q8=static_cast<uint32_t>((uint64_t(total)*256u+count/2u)/count);
    return out;
}
}} // namespace neptun::bt
