// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "practical_cal.hpp"
#include "private_codec.hpp"
#include <cstddef>
namespace neptun_indicator::practical_cal {
// NPM1: exact selected-band integrated-power geometry, pinned SDK.
// 24-byte header followed by sorted eight-byte cells. Entire file digest
// checked before returning a value. No allocation, no writes.
constexpr uint32_t magic=0x314d504eu, sdk_tag=0x5a2d755eu, rate=20000000u;
constexpr unsigned header_bytes=24, row_bytes=8, max_rows=60000;
using Read=bool(*)(void*,uint8_t*,size_t);
struct Key{uint16_t frequency;uint8_t gain,amp;}; // units 100 kHz
struct Match{Cell value{};bool interpolated{},found{};};
inline bool key_valid(Key k){return k.frequency&&k.frequency<=60000&&k.gain<192&&k.amp<=1;}
inline uint32_t order(Key k){return uint32_t(k.frequency)*384u+k.amp*192u+k.gain;}
inline uint16_t u16(const uint8_t* p){return uint16_t(unsigned(p[0])|(unsigned(p[1])<<8));}
inline int16_t i16(const uint8_t* p){const auto v=u16(p);return int16_t(v<=32767?int(v):int(v)-65536);}
inline bool valid_cell(Cell c){
    return (c.correction==unavailable||(c.correction>=-3000&&c.correction<=3000))&&
           (c.terminated_floor==unavailable||(c.terminated_floor>=-1600&&c.terminated_floor<=31));
}
inline uint32_t digest(uint32_t h,const uint8_t* p,unsigned n){
    for(unsigned i=0;i<n;++i)h=(h^p[i])*16777619u;
    return h;
}
// The width changes below 1MHz. Do not interpolate across known
// receiver route boundaries; missing exact points stay unavailable.
inline unsigned segment(unsigned f){return f<10?0:f<23200?1:f<25800?2:3;}
inline int16_t interpolate(int16_t a,int16_t b,unsigned x,unsigned n){
    if(a==unavailable||b==unavailable||!n||x>n)return unavailable;
    const int32_t d=(int32_t(b)-a)*int32_t(x);
    return int16_t(a+(d+(d>=0?int32_t(n/2):-int32_t(n/2)))/int32_t(n));
}
inline bool lookup(uint64_t size,void* ctx,Read read,Key wanted,Match& out){
    out={};
    if(!key_valid(wanted)||!read||size<header_bytes)return false;
    uint8_t h[header_bytes];
    if(!read(ctx,h,sizeof h)||private_codec::get32(h)!=magic||
       private_codec::get32(h+12)!=rate||private_codec::get32(h+16)!=sdk_tag||
       private_codec::get32(h+20)!=private_codec::checksum(h,20))return false;
    const auto count=private_codec::get32(h+4);
    if(!count||count>max_rows||size!=header_bytes+count*row_bytes)return false;
    uint32_t sum=2166136261u,previous=0;
    Match exact{};Cell left{},right{};unsigned lo=0,hi=0;
    for(unsigned i=0;i<count;++i){
        uint8_t p[row_bytes];if(!read(ctx,p,sizeof p))return false;
        const Key k{u16(p),p[2],p[3]};
        const Cell c{i16(p+4),i16(p+6)};
        if(!key_valid(k)||!valid_cell(c)||order(k)<=previous)return false;
        previous=order(k);sum=digest(sum,p,sizeof p);
        if(k.gain!=wanted.gain||k.amp!=wanted.amp)continue;
        if(k.frequency==wanted.frequency){exact.value=c;exact.found=true;}
        else if(k.frequency<wanted.frequency){lo=k.frequency;left=c;}
        else if(!hi){hi=k.frequency;right=c;}
    }
    if(sum!=private_codec::get32(h+8))return false;
    if(exact.found){out=exact;return true;}
    if(lo&&hi&&hi-lo<=5000&&segment(lo)==segment(hi)&&segment(lo)==segment(wanted.frequency)){
        out.value.correction=interpolate(left.correction,right.correction,wanted.frequency-lo,hi-lo);
        out.value.terminated_floor=interpolate(left.terminated_floor,right.terminated_floor,wanted.frequency-lo,hi-lo);
        out.interpolated=out.found=true;
    }
    return true;
}
}
