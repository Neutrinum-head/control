// SPDX-License-Identifier: GPL-2.0-or-later
#include "audio_samples.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
// Independent original implementation retained only in HOST tests.
static bool reference(uint32_t (&out)[neptun_audio::samples],uint32_t hz,uint32_t& phase){
 if(hz<100||hz>4000)return false;
 const uint32_t step=uint32_t((uint64_t(hz)<<32)/24000u);
 for(size_t i=0;i<neptun_audio::samples;++i){
  const uint32_t q=phase>>20;
  const int32_t t=q<2048?int32_t(q)-1024:3071-int32_t(q);
  const size_t edge=i<neptun_audio::samples-1-i?i:neptun_audio::samples-1-i;
  const int32_t gain=int32_t(edge<24?edge:24);
  const int16_t v=int16_t(t*2048*gain/(1024*24));
  const uint32_t u=uint16_t(v);out[i]=u|(u<<16);phase+=step;
 }
 return true;
}
int main(){
 uint32_t pcm[neptun_audio::samples]{},phase=0;
 assert(!neptun_audio::render(pcm,99,phase));
 assert(!neptun_audio::render(pcm,4001,phase));
 for(uint32_t f=100;f<=4000;++f){
  assert(neptun_audio::render(pcm,f,phase));
  assert(pcm[0]==0&&pcm[239]==0);
  for(auto w:pcm){assert(uint16_t(w)==uint16_t(w>>16));int32_t s=int32_t(w&65535);if(s>=32768)s-=65536;assert(s>=-2048&&s<=2048);}
 }
 std::puts("CORE_AUDIO_HOST_PASS frequencies=3901");
 const uint32_t seeds[]={0u,1u,0x000fffffu,0x00100000u,0x7fffffffu,0x80000000u,0xfff00000u,UINT32_MAX};
 uint32_t expected[neptun_audio::samples]{},rng=0x93f12bcd;
 uint32_t continuous=0,continuous_ref=0;
 for(uint32_t f=100;f<=4000;++f){
  assert(neptun_audio::detail::phase_step(f)==uint32_t((uint64_t(f)<<32)/24000u));
  for(uint32_t seed:seeds){
   uint32_t a=seed,b=seed;
   assert(neptun_audio::render(pcm,f,a)&&reference(expected,f,b));
   assert(a==b&&!std::memcmp(pcm,expected,sizeof pcm));
  }
  rng=1664525u*rng+1013904223u;
  uint32_t a=rng,b=rng;
  assert(neptun_audio::render(pcm,f,a)&&reference(expected,f,b));
  assert(a==b&&!std::memcmp(pcm,expected,sizeof pcm));
  assert(neptun_audio::render(pcm,f,continuous)&&reference(expected,f,continuous_ref));
  assert(continuous==continuous_ref&&!std::memcmp(pcm,expected,sizeof pcm));
 }
 for(uint32_t f:{0u,99u,4001u,UINT32_MAX}){
  uint32_t a=0xabcdef01u;
  std::memcpy(expected,pcm,sizeof pcm);
  assert(!neptun_audio::render(pcm,f,a));
  assert(a==0xabcdef01u&&!std::memcmp(pcm,expected,sizeof pcm));
 }
 std::puts("CORE_AUDIO_PHASE_EXACT_HOST_PASS frequencies=3901 bursts=39010 pcm_words=9362400");
}
