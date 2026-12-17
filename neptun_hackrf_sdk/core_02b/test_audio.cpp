// SPDX-License-Identifier: GPL-2.0-or-later
#include "audio_samples.hpp"
#include <cassert>
#include <cstdio>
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
}
