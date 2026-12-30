// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Synthetic-only benchmark harness. The caller owns an immutable input block.
// Clock must be ordered, running, stable, modulo uint32_t, with each
// interval strictly shorter than one wrap. No hardware accesses here.
#include "../a08_3/block_moments.hpp"
#include <cstdint>
#include <cstddef>

namespace neptun_indicator::benchmark {
namespace bm=neptun_indicator::bounded;
enum class Status { Ok, Invalid, CounterFault, CollectorFault, Mismatch };
struct Summary {
    uint64_t total{};
    uint32_t minimum{},maximum{},count{};
    void add(uint32_t value) {
        if(!count||value<minimum)minimum=value;
        if(!count||value>maximum)maximum=value;
        total+=value; ++count;
    }
};
struct Result {
    Summary integer{},fpu{},counter_read{};
    uint32_t samples{},pairs{};
};
inline bool equal(const bm::Block& a,const bm::Block& b) {
    return a.count==b.count&&a.sum_power==b.sum_power&&a.sum_q4==b.sum_q4&&
           a.sum_q4_squared==b.sum_q4_squared&&a.rail_count==b.rail_count&&
           a.peak_power==b.peak_power;
}
constexpr uint32_t max_pairs=1024; // one diagnostic session, not product limit
template<class Clock,class Collector>
Status timed(Clock& clock,Collector& collect,const IQ8* samples,size_t n,
             uint32_t limit,bm::Block& block,Summary& stats) {
    const uint32_t start=clock();
    const bool ok=collect(samples,n,block);
    const uint32_t end=clock();
    const uint32_t elapsed=end-start;
    if(!ok||!bm::valid(block)||block.count!=n)return Status::CollectorFault;
    if(!elapsed||elapsed>limit)return Status::CounterFault;
    stats.add(elapsed);
    return Status::Ok;
}
// Caller supplies collectors as independent functions and an ordered clock;
// target adapter must prevent compiler movement across clock reads.
// Do not run this loop in an ISR. No inferred hardware cycles on HOST.
template<class Clock,class Integer,class Float>
Status run(const IQ8* samples,size_t n,uint32_t pairs,uint32_t limit,
           Clock& clock,Integer& integer,Float& fpu,Result& out) {
    if(!samples||!n||n>bm::max_count||!pairs||pairs>max_pairs||
       (pairs&1u)||!limit||limit>UINT32_MAX/2)return Status::Invalid;
    Result result{};
    result.samples=uint32_t(n);
    result.pairs=pairs;
    // Separate control measurement, no speculative subtraction.
    for(uint32_t k=0;k<pairs;++k) {
        const uint32_t a=clock(),b=clock(),d=b-a;
        if(!d||d>limit)return Status::CounterFault;
        result.counter_read.add(d);
    }
    // Equal untimed warmup and verification.
    bm::Block reference{},other{};
    if(!integer(samples,n,reference)||!fpu(samples,n,other)||
       !bm::valid(reference)||!bm::valid(other)||
       reference.count!=n||other.count!=n)return Status::CollectorFault;
    if(!equal(reference,other))return Status::Mismatch;
    for(uint32_t k=0;k<pairs;++k){
        bm::Block a{},b{};
        Status x=Status::Invalid,y=Status::Invalid;
        if(k&1u) {
            y=timed(clock,fpu,samples,n,limit,b,result.fpu);
            if(y!=Status::Ok)return y;
            x=timed(clock,integer,samples,n,limit,a,result.integer);
            if(x!=Status::Ok)return x;
        }else{
            x=timed(clock,integer,samples,n,limit,a,result.integer);
            if(x!=Status::Ok)return x;
            y=timed(clock,fpu,samples,n,limit,b,result.fpu);
            if(y!=Status::Ok)return y;
        }
        if(!equal(a,b)||!equal(a,reference))return Status::Mismatch;
    }
    out=result;
    return Status::Ok;
}
} // namespace neptun_indicator::benchmark
