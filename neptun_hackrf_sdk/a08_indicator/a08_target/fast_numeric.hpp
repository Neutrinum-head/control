// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <cstring>
#include <cmath>
#include <limits>
namespace neptun_indicator::fast_numeric {
static_assert(sizeof(float)==4&&std::numeric_limits<float>::is_iec559,"binary32");
inline uint32_t bits(float x){uint32_t u;std::memcpy(&u,&x,4);return u;}
inline float number(uint32_t u){float x;std::memcpy(&x,&u,4);return x;}
inline float u64(uint64_t x){return float(uint32_t(x>>32))*0x1p32f+float(uint32_t(x));}
inline float root(float x){
#if defined(__ARM_ARCH_7EM__) && defined(__ARM_FP) && (__ARM_FP & 4)
    float y;asm("vsqrt.f32 %0, %1" : "=t"(y) : "t"(x));return y;
#else
    return std::sqrt(x);
#endif
}
#if defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline float log2_positive(float p){
    uint32_t u=bits(p);int e=int((u>>23)&255u)-127;
    if(e==-127){u=bits(p*0x1p24f);e=int((u>>23)&255u)-127-24;}
    float m=number((u&0x7fffffu)|0x3f800000u);
    if(m>1.41421356237f){m*=0.5f;++e;}
    const float t=(m-1.0f)/(m+1.0f),z=t*t;
    return float(e)+2.88539008178f*t*(1.0f+z*(1.0f/3.0f+z*(1.0f/5.0f+z*(1.0f/7.0f+z/9.0f))));
}
inline float dbfs(float p){return p==0?-std::numeric_limits<float>::infinity():3.01029995664f*(log2_positive(p)-14.0f);}
inline float relative(float p,float ref){return 3.01029995664f*(log2_positive(p)-log2_positive(ref));}
// x is nonnegative; saturation only below the normal FP32 tail.
#if defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline float exp_neg(float x){
    if(x>=87.0f)return 0.0f;
    const int k=int(x*1.44269504089f+0.5f);
    const float r=(float(k)*0.693145751953125f-x)+float(k)*1.42860676533e-6f;
    const float p=1.0f+r*(1.0f+r*(0.5f+r*(1.0f/6.0f+r*(1.0f/24.0f+r*(1.0f/120.0f+r/720.0f)))));
    return p*number(uint32_t(127-k)<<23);
}
inline float weight(float x){
    if(x<0.125f)return x*(1.0f+x*(-0.5f+x*(1.0f/6.0f+x*(-1.0f/24.0f+x/120.0f))));
    return 1.0f-exp_neg(x);
}
inline float mean_power(uint64_t sum,uint32_t n){return u64(sum)*(0x1p-16f/float(n));}
// Exact integer variance numerator is supplied by the existing validator.
// ACT consumes power directly: sqrt(V)/256/N squared is V/(256*N)^2.
inline float variance_power(uint64_t variance,uint32_t n){
    const float inv=0x1p-8f/float(n);return u64(variance)*inv*inv;
}
// Stable peak-minus-mean in ADC units, without subtracting close floats.
// Preconditions: validated Q16 peak/Q8 envelope and N <= 16384.
inline float pulse_excess(uint32_t peak,uint32_t n,uint32_t sum){
    const uint64_t p=uint64_t(peak)*n*n,s=uint64_t(sum)*sum;
    if(p<=s)return 0;
    const float nf=float(n),sf=float(sum);
    return u64(p-s)/(256.0f*nf*(root(float(peak))*nf+sf));
}
inline unsigned led(float db,float low,float inverse,unsigned segments){
    const float x=(db-low)*inverse;
    if(!(x>0))return 0;
    if(x>=float(segments))return segments;
    return unsigned(x+0.5f);
}
}
