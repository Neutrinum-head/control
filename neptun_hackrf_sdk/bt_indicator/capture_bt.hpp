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
};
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
        rf_sum+=static_cast<uint32_t>(i*i+q*q);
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
    return out;
}
}} // namespace neptun::bt
