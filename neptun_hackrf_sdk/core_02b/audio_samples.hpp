// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <cstddef>
namespace neptun_audio {
constexpr uint32_t sample_rate=24000;
constexpr size_t samples=240;
constexpr int32_t amplitude=2048;
namespace detail {
// Exact floor(hz * 2^32 / 24000) for the render() domain 100..4000.
// 2^26 = 178956*375 + 364; 508909*375 - 364*2^19 = 43.
// The positive error is < 1/375 since 43*4000 < 2^19, so it
// cannot cross the next integer on the rational grid of spacing 1/375.
// Both products and the result fit uint32_t. No wide division or LUT.
static_assert(sample_rate==24000,"phase kernel sample rate");
static_assert(43u*4000u<(1u<<19) && 508909u<=UINT32_MAX/4000u,"phase kernel domain");
inline constexpr uint32_t phase_step(uint32_t hz){
 return 178956u*hz+((508909u*hz)>>19);
}
}
// Fixed 10 ms mono-to-stereo triangle burst; bounded gain, no floating point.
// Phase persists across caller-requested bursts; edge envelope reduces clicks.
inline bool render(uint32_t (&out)[samples],uint32_t hz,uint32_t& phase){
 if(hz<100||hz>4000)return false;
 const uint32_t step=detail::phase_step(hz);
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
