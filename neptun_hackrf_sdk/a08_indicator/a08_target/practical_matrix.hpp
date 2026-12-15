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
// Lexicographic key: valid gain fits 8 bits and AMP fits one bit.
// Holes in the rank are intentional; NPM1 wire order is unchanged.
inline uint32_t order(Key k){return (uint32_t(k.frequency)<<9)|(uint32_t(k.amp)<<8)|k.gain;}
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
// One verified sequential pass. Visitor state is private scratch: never
// publish any result until this function has accepted the complete file.
template<class Visitor>
inline bool scan(uint64_t size,void* ctx,Read read,Visitor visit){
    if(!read||size<header_bytes)return false;
    uint8_t p[header_bytes];
    if(!read(ctx,p,sizeof p)||private_codec::get32(p)!=magic||
       private_codec::get32(p+12)!=rate||private_codec::get32(p+16)!=sdk_tag||
       private_codec::get32(p+20)!=private_codec::checksum(p,20))return false;
    const auto count=private_codec::get32(p+4);
    const auto expected=private_codec::get32(p+8);
    if(!count||count>max_rows||size!=header_bytes+count*row_bytes)return false;
    uint32_t sum=2166136261u,previous=0;
    for(unsigned i=0;i<count;++i){
        if(!read(ctx,p,row_bytes))return false;
        const Key k{u16(p),p[2],p[3]};
        const Cell c{i16(p+4),i16(p+6)};
        const uint32_t rank=order(k);
        if(!key_valid(k)||!valid_cell(c)||rank<=previous)return false;
        previous=rank;sum=digest(sum,p,row_bytes);
        visit(k,c);
    }
    return sum==expected;
}
// Exact point is the inclusive left endpoint. An explicitly unavailable
// field remains unavailable; never search past an invalid field.
struct Bracket {
    // Empty endpoints are represented by frequency zero, not Cell values.
    // Zero-fill scratch instead of copying a nonzero aggregate constant
    // from an anonymous .rodata pool in the external ARM image.
    Cell left{0,0},right{0,0};
    uint16_t lo{},hi{};
    void observe(Key wanted,Key k,Cell c){
        if(k.gain!=wanted.gain||k.amp!=wanted.amp)return;
        if(k.frequency<=wanted.frequency){lo=k.frequency;left=c;}
        else if(!hi){hi=k.frequency;right=c;}
    }
    Match result(Key wanted)const{
        Match out{};
        if(lo==wanted.frequency){out.value=left;out.found=true;}
        else if(lo&&hi&&hi-lo<=5000&&segment(lo)==segment(hi)){
            // By construction lo < wanted.frequency < hi.
            // Do not interpolate nominal gain across the source waveform boundary.
            // Terminated floor is independent of the generator.
            out.value.correction=lo<=9000&&hi>9000?unavailable:
                interpolate(left.correction,right.correction,wanted.frequency-lo,hi-lo);
            out.value.terminated_floor=interpolate(left.terminated_floor,right.terminated_floor,wanted.frequency-lo,hi-lo);
            out.interpolated=out.found=true;
        }
        return out;
    }
};
inline bool lookup(uint64_t size,void* ctx,Read read,Key wanted,Match& out){
    out={};if(!key_valid(wanted))return false;
    Bracket scratch{};
    if(!scan(size,ctx,read,[&](Key k,Cell c){scratch.observe(wanted,k,c);}))return false;
    out=scratch.result(wanted);return true;
}
// A caller-owned snapshot of the exact requested contexts. Prepare only
// while RX is retired. No allocation or SD operation in get(). Rebuild
// on profile/geometry/gain or matrix revision change; never reuse across
// unverified device identities. The caller still owns file close checks.
template<unsigned Capacity>
class Client {
    static_assert(Capacity>0&&Capacity<=32,"bounded practical calibration cache");
    Key keys_[Capacity]{};
    Match values_[Capacity]{};
    unsigned count_{};
public:
    void reset(){count_=0;}
    bool prepare(uint64_t size,void* ctx,Read read,const Key* keys,unsigned n){
        reset();
        if(!keys||!n||n>Capacity)return false;
        Bracket scratch[Capacity]{};
        for(unsigned i=0;i<n;++i)if(!key_valid(keys[i]))return false;
        if(!scan(size,ctx,read,[&](Key k,Cell c){
            for(unsigned i=0;i<n;++i)scratch[i].observe(keys[i],k,c);
        }))return false;
        for(unsigned i=0;i<n;++i){
            keys_[i]=keys[i];values_[i]=scratch[i].result(keys[i]);
        }
        count_=n;return true;
    }
    bool get(Key key,Match& out)const{
        out={};if(!key_valid(key))return false;
        const auto rank=order(key);
        for(unsigned i=0;i<count_;++i)if(order(keys_[i])==rank){
            out=values_[i];return true;
        }
        return false;
    }
};
}
