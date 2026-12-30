// SPDX-License-Identifier: GPL-2.0-or-later
#include "native_fp32.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_indicator;
namespace f=native_fp32;
namespace w=neptun_ipc;
int main(){
 channel::Settings cfg{};cfg.profile_generation=7;cfg.id=9;cfg.max_age_us=1000000;cfg.range={99900000,100100000};
 cfg.audio=true;cfg.mode=channel::Mode::Manual;
 cfg.tone_scale.low=-100;cfg.tone_scale.high=-20;cfg.tone_scale.min_hz=100;cfg.tone_scale.max_hz=4000;cfg.tone_scale.squelch=-90;
 for(unsigned mode:{0u,3u}){
  f::State state;assert(state.configure(cfg,0,7000000000LL)&&state.set_running(true));
  f::Context context{true,5000000};context.sound_mode=uint8_t(mode);
  for(unsigned k=1;k<=4096;++k){
   fractional_moments::Block b{};
   const uint32_t x=4096u+k%4096u,y=x+(k%64u)*128u;
   b.count=2048;b.sum_envelope=(x+y)*1024u;b.peak_power=y*y;
   b.sum_power=b.sum_envelope_squared=(uint64_t(x)*x+uint64_t(y)*y)*1024u;
   context.track_rise=bool(k&1u);context.rise_offset_hz=int32_t(k%37u)*100;
   w::IndicatorResult result{};
   assert(state.measure(state.ticket(),k,{true,k,uint64_t(k)*1000,1000},b,5000000,context,result));
   uint8_t payload[68];assert(w::pack_result(payload,result));
   assert(std::fwrite(payload,1,sizeof payload,stdout)==sizeof payload);
  }
 }
}
