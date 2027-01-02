// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <cstddef>
namespace neptun_audio {
constexpr uint32_t sample_rate=24000;
constexpr size_t samples=240;
constexpr int32_t amplitude=2048;
// Fixed 10 ms mono-to-stereo triangle burst; bounded gain, no floating point.
// Phase persists across caller-requested bursts; edge envelope reduces clicks.
inline bool render(uint32_t (&out)[samples],uint32_t hz,uint32_t& phase){
 if(hz<100||hz>4000)return false;
 const uint32_t step=uint32_t((uint64_t(hz)<<32)/sample_rate);
 for(size_t i=0;i<samples;++i){
  const uint32_t q=phase>>20;
  const int32_t t=q<2048?int32_t(q)-1024:3071-int32_t(q);
  const size_t edge=i<samples-1-i?i:samples-1-i;
  const int32_t gain=int32_t(edge<24?edge:24);
  const int16_t v=int16_t(t*amplitude*gain/(1024*24));
  const uint32_t u=uint16_t(v);out[i]=u|(u<<16);phase+=step;
 }
 return true;
}
}
