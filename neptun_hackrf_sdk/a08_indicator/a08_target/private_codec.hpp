// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ipc_shared.hpp"
// Private local byte codec, not a new wire format. Share the exact pinned
// CORE operations on M0 and M4; shared byte operations keep all barriers.
namespace neptun_indicator::private_codec {
namespace w=neptun_ipc;
#if defined(__ARM_ARCH_6M__) || defined(__ARM_ARCH_7EM__)
#define NEPTUN_CODEC_SHARED __attribute__((noipa))
#else
#define NEPTUN_CODEC_SHARED
#endif
#if !defined(__ARM_ARCH_7EM__) && !defined(NEPTUN_RF_CAL_ROLE)
// These five pinned byte primitives are already linked into INDICATOR
// M0. Using declarations select exactly those operations, not wrappers.
// Volatile shared snapshots and commit ordering below are unchanged.
using w::put32;
using w::get32;
using w::put64;
using w::get64;
using w::checksum;
#else
NEPTUN_CODEC_SHARED inline void put32(uint8_t* p,uint32_t v){w::put32(p,v);}
NEPTUN_CODEC_SHARED inline uint32_t get32(const uint8_t* p){return w::get32(p);}
NEPTUN_CODEC_SHARED inline void put64(uint8_t* p,uint64_t v){put32(p,uint32_t(v));put32(p+4,uint32_t(v>>32));}
NEPTUN_CODEC_SHARED inline uint64_t get64(const uint8_t* p){return uint64_t(get32(p))|(uint64_t(get32(p+4))<<32);}
NEPTUN_CODEC_SHARED inline uint32_t checksum(const uint8_t* p,size_t n){return w::checksum(p,n);}
#endif
NEPTUN_CODEC_SHARED inline bool snapshot(const volatile uint8_t* src,uint8_t* dst,size_t n,uint8_t marker){
    if(src[0]!=marker)return false;
    w::shared_barrier();
    for(size_t i=0;i<n;++i)dst[i]=src[i];
    w::shared_barrier();
    for(size_t i=0;i<n;++i)if(dst[i]!=src[i])return false;
    return dst[0]==marker;
}
NEPTUN_CODEC_SHARED inline void publish(volatile uint8_t* dst,const uint8_t* src,size_t n){
    dst[0]=0;w::shared_barrier();
    for(size_t i=1;i<n;++i)dst[i]=src[i];
    w::shared_barrier();dst[0]=src[0];w::shared_barrier();
}
// All private retired-slot messages have these same fields.
// Marker, status, reserved bytes and payload range remain caller checks.
NEPTUN_CODEC_SHARED inline bool retired_header(const uint8_t (&p)[64],w::Identity id,uint8_t type){
    return p[1]=='N'&&p[2]==type&&p[3]==1&&get32(p+8)==id.transaction&&
        get64(p+12)==id.epoch&&get32(p+60)==checksum(p+1,59);
}
// Exact existing retired control record, shared by G/P/R/T encoders.
// No change to marker-last commit, field offsets, identity or checksum.
NEPTUN_CODEC_SHARED inline void encode_retired(uint8_t (&p)[64],w::Identity id,uint8_t marker,uint8_t type,uint8_t value,uint8_t aux,uint32_t word){
    for(unsigned i=0;i<64;++i)p[i]=0;
    p[0]=marker;p[1]='N';p[2]=type;p[3]=1;p[4]=value;p[5]=aux;
    put32(p+8,id.transaction);put64(p+12,id.epoch);put32(p+20,word);
    put32(p+60,checksum(p+1,59));
}
#undef NEPTUN_CODEC_SHARED
}
