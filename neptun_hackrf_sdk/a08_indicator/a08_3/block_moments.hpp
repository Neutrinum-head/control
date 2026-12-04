// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Bounded host candidate for synthetic, already-separated C8 blocks.
// No device, RF selection, timing, audio, allocation, or SDK imports.
#include "../indicator_math.hpp"
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <limits>

namespace neptun_indicator::bounded {
constexpr uint32_t max_power=32768;
constexpr uint32_t max_count=UINT32_MAX/max_power;
constexpr uint32_t max_q4=2896;
constexpr uint32_t chunk_count=UINT32_MAX/(max_q4*max_q4);
static_assert(max_count==131071 && chunk_count==512,"arithmetic bounds");
static_assert(uint64_t(max_count)*max_q4<=UINT32_MAX,"envelope sum");
static_assert(uint64_t(max_count)*max_count*max_q4*max_q4<=UINT64_MAX,"variance");
enum class Path { Integer, FloatCorrected };
namespace detail {
// Input p is exact C8 squared magnitude: 0..32768.
inline uint32_t root_floor(uint32_t n) {
    uint32_t root=0,bit=1u<<22;
    while(bit>n) bit>>=2;
    while(bit){
        if(n>=root+bit){n-=root+bit;root=(root>>1)+bit;}
        else root>>=1;
        bit>>=2;
    }
    return root;
}
template<Path path> inline uint32_t envelope(uint32_t p) {
    const uint32_t n=p<<8;
    if constexpr(path==Path::Integer){
        const uint32_t q=root_floor(n);
        return q+uint32_t(n-q*q>q);
    }else{
        uint32_t q=uint32_t(std::sqrt(float(n))+0.5f);
        // Correct rounding at exact integer boundaries, even when float
        // rounds a value close to a half-integer onto that half-integer.
        if(q && n<q*q-q+1) --q;
        else if(n>=q*q+q+1) ++q;
        return q;
    }
}
}
template<Path path> inline bool envelope_q4(uint32_t p,uint32_t& out) {
    if(p>max_power)return false;
    out=detail::envelope<path>(p);return true;
}
struct Block {
    uint64_t sum_q4_squared{};
    uint32_t count{},sum_power{},sum_q4{},rail_count{},peak_power{};
};
inline bool valid(const Block& b) {
    if(!b.count||b.count>max_count||b.sum_power>b.count*max_power||
       b.peak_power>max_power||b.peak_power>b.sum_power||
       b.rail_count>b.count||b.sum_q4>b.count*max_q4||
       b.sum_q4_squared>uint64_t(b.sum_q4)*max_q4)return false;
    if(uint64_t(b.sum_power)>uint64_t(b.count)*b.peak_power)return false;
    if((b.sum_power==0)!=(b.sum_q4==0))return false;
    return uint64_t(b.count)*b.sum_q4_squared>=uint64_t(b.sum_q4)*b.sum_q4;
}
template<Path path,class Reader> inline bool collect_read(Reader read,size_t count,Block& out) {
    if(!count||count>max_count)return false;
    Block b{};
    b.count=uint32_t(count);
    // The chunk bound permits a 32-bit sum of Q4 squares in the
    // sample loop. Widen once per chunk, not once per sample.
    for(size_t pos=0;pos<count;){
        const size_t stop=pos+std::min(size_t(chunk_count),count-pos);
        uint32_t local_q4_squared=0;
        for(;pos<stop;++pos){
            const IQ8 s=read(pos);
            const uint32_t p=neptun_indicator::power(s);
            const uint32_t q=detail::envelope<path>(p);
            b.sum_power+=p;
            b.sum_q4+=q;
            local_q4_squared+=q*q;
            if(p>b.peak_power)b.peak_power=p;
            if(s.i==-128||s.i==127||s.q==-128||s.q==127)++b.rail_count;
        }
        b.sum_q4_squared+=local_q4_squared;
    }
    if(!valid(b))return false;
    out=b;return true;
}
template<Path path> inline bool collect(const IQ8* src,size_t count,Block& out) {
    if(!src)return false;
    return collect_read<path>([src](size_t i){return src[i];},count,out);
}
inline bool merge(const Block& a,const Block& b,Block& out) {
    if(!valid(a)||!valid(b)||a.count>max_count-b.count)return false;
    Block m{a.sum_q4_squared+b.sum_q4_squared,a.count+b.count,
        a.sum_power+b.sum_power,a.sum_q4+b.sum_q4,a.rail_count+b.rail_count,
        std::max(a.peak_power,b.peak_power)};
    if(!valid(m))return false;
    out=m;return true;
}
// Population variance numerator in Q8. Both moments describe the SAME
// quantized envelope. Using exact RF power minus rounded envelope mean
// squared instead would create false activity on constant envelopes.
inline bool variance_numerator(const Block& b,uint64_t& out) {
    if(!valid(b))return false;
    out=uint64_t(b.count)*b.sum_q4_squared-uint64_t(b.sum_q4)*b.sum_q4;
    return true;
}
} // namespace neptun_indicator::bounded
