// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <cstddef>
namespace neptun_f11 {
constexpr uint32_t rx_rate=2500000u;
constexpr unsigned max_shift=9, block_samples=2048, chunk_samples=512, warm_outputs=62;
// Exact rational rate: never truncate 2.5 MHz / 512 to an integer Hz.
struct Plan {
    uint32_t span_hz{}; unsigned shift{}, fft{};
    constexpr unsigned decimation() const {return 1u<<shift;}
    constexpr unsigned raw_per_frame() const {return fft*decimation();}
    constexpr unsigned raw_warmup_bound() const {return warm_outputs*decimation();}
    constexpr bool valid() const {
        return span_hz>=1000u && span_hz<=625000u && shift>=1 && shift<=max_shift &&
          (fft==256||fft==512||fft==1024||fft==2048) &&
          uint64_t(span_hz)*2*decimation()<=rx_rate;
    }
};
constexpr Plan plan(uint32_t span_hz,unsigned fft){
    Plan p{span_hz,1,fft};
    if(!p.valid())return {};
    while(p.shift<max_shift && uint64_t(span_hz)*2*(2u<<p.shift)<=rx_rate)++p.shift;
    return p;
}
// One exact frequency coordinate uses 1/(2048*512) Hz. No FP64 on target.
constexpr int64_t frequency_units=2048LL*512;
constexpr int64_t bin_offset_units(Plan p,unsigned k){
    return p.valid()&&k<p.fft ? (int64_t(k)-int64_t(p.fft/2))*rx_rate*(frequency_units/(p.fft*p.decimation())):0;
}
// The backend owns FIR histories. Process receives a contiguous raw DMA block
// and returns its filtered outputs, valid only until its next call. Collector
// never joins across missing, repeated, stale or retuned blocks. Caller owns
// raw buffers and the FFT workspace; no allocation and no raw-frame-sized RAM.
// Sequence is the producer's actual DMA completion sequence, NOT a counter
// synthesized by the consumer. A discontinuity invalidates the entire frame.
template<class Backend> class Collector {
    Backend& fir_; Plan p_{}; uint32_t epoch_{},next_{};
    unsigned warm_{},used_{}; bool active_{false},complete_{false};
public:
    explicit Collector(Backend& f):fir_(f){}
    bool begin(Plan p,uint32_t epoch,uint32_t first_seq){
        active_=complete_=false;used_=0;
        if(!p.valid()||!epoch||!first_seq||!fir_.reset(p.shift))return false;
        p_=p;epoch_=epoch;next_=first_seq;warm_=warm_outputs;active_=true;return true;
    }
    void invalidate(){active_=complete_=false;used_=0;}
    bool ready()const{return complete_;}
    unsigned used()const{return used_;}
    template<class Raw,class Sink> bool feed(uint32_t epoch,uint32_t seq,const Raw* raw,unsigned n,Sink&& sink){
        if(!active_||epoch!=epoch_||seq!=next_||seq==UINT32_MAX||!raw||n!=block_samples){invalidate();return false;}
        ++next_;
        for(unsigned offset=0;offset<n;offset+=chunk_samples){
            const auto out=fir_.process(raw+offset,chunk_samples,p_.shift);
            if(!out.p||out.count!=chunk_samples/p_.decimation()){invalidate();return false;}
            for(unsigned k=0;k<out.count;++k){
                if(warm_){--warm_;continue;}
                if(!sink(used_,out.p[k])){invalidate();return false;}
                if(++used_==p_.fft){active_=false;complete_=true;return true;}
            }
        }
        return true;
    }
};
}
