// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ipc_wire.hpp"
namespace neptun_ipc {
struct IndicatorRequest {
 uint64_t profile,channel,start_hz,stop_hz;
};
struct IndicatorResult {
 uint64_t profile,channel,sequence,end_ticks;
 uint32_t ticks_per_second,valid_mask,primary_count,secondary_count;
 int16_t primary_db10,secondary_db10,absolute_db10,comparison_db10;
 uint16_t tone_hz;
 uint8_t quality,unit;
};
// Candidate semantics: unit 1=dBFS, 2=dBm, 3=relative dB.
// Validity mask bits 0..3 correspond to the four dB10 fields;
// bit4/5 counts; bit6 tone. Quality 1=valid, 2=partial.
// Counts and tone are presentation values, not hardware commands.
inline bool request_valid(const IndicatorRequest& r){
 return r.profile&&r.channel&&r.start_hz<r.stop_hz;
}
inline bool pack_request(uint8_t (&p)[36],const IndicatorRequest& r){
 if(!request_valid(r))return false;
 put64(p,r.profile);put64(p+8,r.channel);put64(p+16,r.start_hz);put64(p+24,r.stop_hz);
 p[32]=uint8_t(Kind::Indicator);p[33]=p[34]=p[35]=0;return true;
}
inline bool unpack_request(const uint8_t (&p)[36],IndicatorRequest& out){
 const IndicatorRequest r{get64(p),get64(p+8),get64(p+16),get64(p+24)};
 if(p[32]!=uint8_t(Kind::Indicator)||p[33]||p[34]||p[35]||!request_valid(r))return false;
 out=r;return true;
}
inline void put16(uint8_t* p,uint16_t v){p[0]=uint8_t(v);p[1]=uint8_t(v>>8);}
inline uint16_t get16(const uint8_t* p){return uint16_t(uint16_t(p[0])|(uint16_t(p[1])<<8));}
inline int16_t get_signed16(const uint8_t* p){
 const uint16_t v=get16(p);return int16_t(v<=32767u?int32_t(v):int32_t(v)-65536);
}
inline bool result_valid(const IndicatorResult& r){
 return r.profile&&r.channel&&r.sequence&&r.ticks_per_second&&
 !(r.valid_mask&~127u)&&r.valid_mask&&(r.quality==1||r.quality==2)&&r.unit>=1&&r.unit<=3;
}
inline bool pack_result(uint8_t (&p)[68],const IndicatorResult& r){
 if(!result_valid(r))return false;
 for(size_t i=0;i<68;++i)p[i]=0;
 put64(p,r.profile);put64(p+8,r.channel);put64(p+16,r.sequence);put64(p+24,r.end_ticks);
 put32(p+32,r.ticks_per_second);put32(p+36,r.valid_mask);
 put32(p+40,r.primary_count);put32(p+44,r.secondary_count);
 put16(p+48,uint16_t(r.primary_db10));put16(p+50,uint16_t(r.secondary_db10));
 put16(p+52,uint16_t(r.absolute_db10));put16(p+54,uint16_t(r.comparison_db10));
 put16(p+56,r.tone_hz);p[58]=r.quality;p[59]=r.unit;return true;
}
inline bool unpack_result(const uint8_t (&p)[68],const IndicatorRequest& request,IndicatorResult& out){
 for(size_t i=60;i<68;++i)if(p[i])return false;
 const IndicatorResult r{get64(p),get64(p+8),get64(p+16),get64(p+24),
 get32(p+32),get32(p+36),get32(p+40),get32(p+44),
 get_signed16(p+48),get_signed16(p+50),get_signed16(p+52),get_signed16(p+54),
 get16(p+56),p[58],p[59]};
 if(!request_valid(request)||!result_valid(r)||r.profile!=request.profile||r.channel!=request.channel)return false;
 out=r;return true;
}
}
