// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ipc_shared.hpp"
#include "private_codec.hpp"
namespace neptun_indicator::rf_diag {
namespace w=neptun_ipc;
// Only called by the serialized owner after transport retirement.
#if defined(__ARM_ARCH_6M__)
#define NEPTUN_SLOT_SHARED __attribute__((noipa))
#else
#define NEPTUN_SLOT_SHARED
#endif
NEPTUN_SLOT_SHARED inline bool read_slot(volatile uint8_t* b,size_t extent,uint8_t marker,uint8_t (&p)[64]){
    if(!b||extent!=512)return false;
    const auto* src=b+w::window_offset+w::request_offset;
    if(src[0]!=marker)return false;
    w::shared_barrier();
    for(unsigned i=0;i<64;++i)p[i]=src[i];
    w::shared_barrier();
    for(unsigned i=0;i<64;++i)if(src[i]!=p[i])return false;
    return p[0]==marker;
}
NEPTUN_SLOT_SHARED inline void write_slot(volatile uint8_t* b,const uint8_t (&p)[64]){
    auto* dst=b+w::window_offset+w::request_offset;
    dst[0]=0;w::shared_barrier();
    for(unsigned i=1;i<64;++i)dst[i]=p[i];
    w::shared_barrier();dst[0]=p[0];w::shared_barrier();
}
#undef NEPTUN_SLOT_SHARED
// Last single 2048-sample raw block; values in ADC counts, not dBm.
struct Stats {
    int32_t sum_i{},sum_q{};
    uint32_t sum_power{},peak_power{},rails{},rate{},capture_ms{},dsp_ms{};
};
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool valid(const Stats& s){
    return s.sum_i>=-262144&&s.sum_i<=260096&&s.sum_q>=-262144&&s.sum_q<=260096&&
        s.peak_power<=32768&&s.sum_power<=2048u*s.peak_power&&s.rails<=2048&&
        (s.rate==5000000||s.rate==10000000||s.rate==20000000);
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool completion_status(const w::SharedWindow& wire,w::Identity id,uint8_t& status){
    uint8_t done[32];
    if(!wire.snapshot(w::Kind::Completion,id,done,sizeof done))return false;
    status=done[24];return true;
}
inline bool completion(const w::SharedWindow& wire,w::Identity id){
    uint8_t status=0;
    return completion_status(wire,id,status)&&
        (status==uint8_t(w::Status::Complete)||status==uint8_t(w::Status::NoData));
}
inline bool publish(volatile uint8_t* b,size_t extent,w::Identity id,const Stats& s){
    if(!b||extent!=512||!valid(s))return false;
    w::SharedWindow wire(b,extent);
    if(!completion(wire,id))return false;
    uint8_t p[64];for(unsigned i=0;i<64;++i)p[i]=0;
    p[1]='N';p[2]='D';p[3]=1;
    private_codec::put32(p+8,id.transaction);private_codec::put64(p+12,id.epoch);
    private_codec::put32(p+20,uint32_t(s.sum_i));private_codec::put32(p+24,uint32_t(s.sum_q));
    private_codec::put32(p+28,s.sum_power);private_codec::put32(p+32,s.peak_power);
    private_codec::put32(p+36,s.rails);private_codec::put32(p+40,s.rate);
    private_codec::put32(p+44,s.capture_ms);private_codec::put32(p+48,s.dsp_ms);
    private_codec::put32(p+60,private_codec::checksum(p+1,59));
    p[0]=0xaa;write_slot(b,p);return true;
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool collect(volatile uint8_t* b,size_t extent,w::Identity id,Stats& s){
    if(!b||extent!=512)return false;
    w::SharedWindow wire(b,extent);
    if(!completion(wire,id))return false;
    uint8_t p[64];if(!read_slot(b,extent,0xaa,p))return false;
    if(p[0]!=0xaa||!private_codec::retired_header(p,id,'D'))return false;
    const uint32_t a=private_codec::get32(p+20),q=private_codec::get32(p+24);
    // Decode bounded two's-complement without implementation-defined casts.
    if((a>260096&&a<0xfffc0000u)||(q>260096&&q<0xfffc0000u))return false;
    s.sum_i=a<=260096?int32_t(a):-int32_t(0u-a);
    s.sum_q=q<=260096?int32_t(q):-int32_t(0u-q);
    s.sum_power=private_codec::get32(p+28);s.peak_power=private_codec::get32(p+32);
    s.rails=private_codec::get32(p+36);s.rate=private_codec::get32(p+40);
    s.capture_ms=private_codec::get32(p+44);s.dsp_ms=private_codec::get32(p+48);
    return valid(s);
}
}
