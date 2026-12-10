// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "compact_halfband.hpp"
namespace neptun_f11 {
// Five symmetric pair accumulations, one center term and one endpoint
// correction. Every prefix of the pair sum fits signed 32 bits for ANY
// int16 input, including -32768. Full sum requires a wider accumulator.
constexpr int32_t abs19(int32_t v){return v<0?-v:v;}
constexpr int64_t pair_l1_19(){int64_t sum=0;for(auto h:Taps19::pairs)sum+=2*abs19(h);return sum;}
constexpr int64_t side_bound19=32768LL*pair_l1_19();
constexpr int64_t total_bound19=side_bound19+32768LL*(32767+abs19(Taps19::asym));
static_assert(side_bound19==1804402688LL&&side_bound19<=INT32_MAX,"SMLAD prefix bound");
static_assert(total_bound19+32768>INT32_MAX,"full sum must not be SMLAD int32");
constexpr uint32_t pack16(int16_t a,int16_t b){return uint32_t(uint16_t(a))|(uint32_t(uint16_t(b))<<16);}
// Store packed coefficients once, not separately per stage.
struct PackedTaps19 {
    uint32_t h[5]{};
    constexpr PackedTaps19(){for(unsigned k=0;k<5;++k)h[k]=pack16(Taps19::pairs[k],Taps19::pairs[k]);}
};
inline constexpr PackedTaps19 packed_taps19{};
inline uint32_t packed_iq19(const IQ16* v){
#if defined(__ARM_FEATURE_DSP) && !defined(NEPTUN_FORCE_PORTABLE_SIMD) && defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    uint32_t bits;__builtin_memcpy(&bits,__builtin_assume_aligned(v,4),sizeof(bits));return bits;
#else
    return pack16(v->i,v->q);
#endif
}
inline uint32_t pack_i19(uint32_t a,uint32_t b){
#if defined(__ARM_FEATURE_DSP) && !defined(NEPTUN_FORCE_PORTABLE_SIMD)
    uint32_t out;asm("pkhbt %0, %1, %2, lsl #16":"=r"(out):"r"(a),"r"(b));return out;
#else
    return (a&65535u)|(b<<16);
#endif
}
inline uint32_t pack_q19(uint32_t a,uint32_t b){
#if defined(__ARM_FEATURE_DSP) && !defined(NEPTUN_FORCE_PORTABLE_SIMD)
    uint32_t out;asm("pkhtb %0, %1, %2, asr #16":"=r"(out):"r"(b),"r"(a));return out;
#else
    return (b&0xffff0000u)|(a>>16);
#endif
}
constexpr int32_t signed_half(uint32_t x){const auto v=x&65535u;return int32_t(v)-((v&32768u)?65536:0);}
inline int32_t dual_mac19(uint32_t x,uint32_t h,int32_t a){
#if defined(__ARM_FEATURE_DSP) && !defined(NEPTUN_FORCE_PORTABLE_SIMD)
    int32_t out;
    asm("smlad %0, %1, %2, %3" : "=r"(out):"r"(x),"r"(h),"r"(a):"cc");
    return out;
#else
    return a+signed_half(x)*signed_half(h)+signed_half(x>>16)*signed_half(h>>16);
#endif
}
// Saturating addition is exact for the ultimate saturated Q16 result:
// once the full dot product crosses int32 range, final int16 is already
// at the corresponding rail. The rounding offset is applied with saturation
// as well; arithmetic floor of the upper half gives ties away from zero.
inline int32_t sat_add19(int32_t a,int32_t b){
#if defined(__ARM_FEATURE_DSP) && !defined(NEPTUN_FORCE_PORTABLE_SIMD)
    int32_t out;asm("qadd %0, %1, %2" : "=r"(out):"r"(a),"r"(b):"cc");return out;
#else
    const int64_t sum=int64_t(a)+b;
    return sum>INT32_MAX?INT32_MAX:sum<INT32_MIN?INT32_MIN:int32_t(sum);
#endif
}
inline int16_t quantize19(int32_t side,int32_t center){
    const int32_t a=sat_add19(side,center);
    const int32_t rounded=sat_add19(a,a<0?32767:32768);
    return int16_t(signed_half(uint32_t(rounded)>>16));
}
// Share existing stage storage, reset, rounding, and streaming backend.
// No new RAM or coefficient copy per stage. Full-Q16 result is exact.
struct SimdHalfband19 : CompactStage<Taps19> {
    bool push(IQ16 x,IQ16& out){
        if(!pending){even[pos&(Taps19::even_ring-1u)]=x;pending=true;return false;}
        odd[pos]=odd[pos+Taps19::ring]=x;
        const auto* p=odd+((pos+Taps19::ring-(Taps19::odd_count-1u))&(Taps19::ring-1u));
        const auto c=even[(pos+Taps19::even_ring-Taps19::center_delay)&(Taps19::even_ring-1u)];
        int32_t i=0,q=0;
        for(unsigned k=0;k<5;++k){
            const uint32_t a=packed_iq19(p+k),b=packed_iq19(p+9-k),h=packed_taps19.h[k];
            i=dual_mac19(pack_i19(a,b),h,i);
            q=dual_mac19(pack_q19(a,b),h,q);
        }
        // Keep the center and side sum separate until final saturation.
        // No 64-bit arithmetic needed in the M4 hot path.
        out={quantize19(i,int32_t(c.i)*32767+Taps19::asym*int32_t(x.i)),
             quantize19(q,int32_t(c.q)*32767+Taps19::asym*int32_t(x.q))};
        pos=(pos+1)&(Taps19::ring-1u);pending=false;return true;
    }
};
using SimdHalfband19Backend=CompactBackend<SimdHalfband19>;
static_assert(alignof(SimdHalfband19)>=4&&sizeof(IQ16)==4&&__builtin_offsetof(IQ16,i)==0&&__builtin_offsetof(IQ16,q)==2&&__builtin_offsetof(CompactStage<Taps19>,odd)==0,"packed aligned storage");
static_assert(sizeof(SimdHalfband19)==sizeof(ShortHalfband),"state ABI unchanged");
static_assert(sizeof(SimdHalfband19Backend)==sizeof(ShortHalfbandBackend),"backend ABI unchanged");
}
