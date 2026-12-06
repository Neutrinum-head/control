// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ipc_shared.hpp"
#include "rf_diag.hpp"
namespace neptun_indicator::audio_ack {
namespace w=neptun_ipc;
// Only after a complete, synchronously collected CORE transaction. The
// retired request slot is overwritten; completion and result remain intact.
// The next CORE request replaces this slot. No new shared address or ABI.
constexpr uint8_t committed=0xa8;
constexpr size_t size=64;
inline void encode(uint8_t (&p)[size],w::Identity id,uint32_t hz,bool ok){
    for(size_t i=0;i<size;++i)p[i]=0;
    p[1]='N';p[2]='T';p[3]=1;p[4]=ok?1:2;
    w::put32(p+8,id.transaction);w::put64(p+12,id.epoch);w::put32(p+20,hz);
    w::put32(p+60,w::checksum(p+1,59));p[0]=committed;
}
inline bool valid(const uint8_t (&p)[size],w::Identity id,uint32_t hz){
    if(!id.epoch||!id.transaction||hz<100||hz>4000||p[0]!=committed||
       p[1]!='N'||p[2]!='T'||p[3]!=1||p[4]!=1||
       w::get32(p+8)!=id.transaction||w::get64(p+12)!=id.epoch||
       w::get32(p+20)!=hz||w::get32(p+60)!=w::checksum(p+1,59))return false;
    for(size_t i=5;i<8;++i)if(p[i])return false;
    for(size_t i=24;i<60;++i)if(p[i])return false;
    return true;
}
// A completed capture may already have retired its request into a checked
// diagnostic record. Neither path authorizes sound on NoData or wrong identity.
inline bool tone_ready(volatile uint8_t* b,size_t extent,w::Identity id){
    if(!b||extent!=512||!id.epoch||!id.transaction)return false;
    w::SharedWindow wire(b,extent);
    uint8_t done[32],request[64];
    if(!wire.snapshot(w::Kind::Completion,id,done,sizeof done)||done[24]!=uint8_t(w::Status::Complete))return false;
    if(wire.snapshot(w::Kind::Request,id,request,sizeof request))return true;
    rf_diag::Stats raw{};
    return rf_diag::collect(b,extent,id,raw)&&!raw.rails;
}
inline bool publish(volatile uint8_t* b,size_t extent,w::Identity id,uint32_t hz,bool ok,bool overload=false){
    if(!b||extent!=512||!id.epoch||!id.transaction)return false;
    if(overload){
        w::SharedWindow wire(b,extent);
        uint8_t old[64],done[32];
        if(!wire.snapshot(w::Kind::Request,id,old,sizeof old)||
           !wire.snapshot(w::Kind::Completion,id,done,sizeof done)||
           done[24]!=uint8_t(w::Status::NoData))return false;
    }else if(!tone_ready(b,extent,id))return false;
    uint8_t p[size];encode(p,id,hz,ok);
    if(overload){if(!hz||hz>2048)return false;p[2]='O';w::put32(p+60,w::checksum(p+1,59));p[0]=0xa9;}
    auto* dst=b+w::window_offset+w::request_offset;
    dst[0]=0;w::shared_barrier();
    for(size_t i=1;i<size;++i)dst[i]=p[i];
    w::shared_barrier();dst[0]=p[0];w::shared_barrier();return true;
}
inline bool collect(volatile uint8_t* b,size_t extent,w::Identity id,uint32_t hz){
    if(!b||extent!=512)return false;
    const auto* src=b+w::window_offset+w::request_offset;
    if(src[0]!=committed)return false;
    uint8_t p[size];w::shared_barrier();
    for(size_t i=0;i<size;++i)p[i]=src[i];
    w::shared_barrier();
    for(size_t i=0;i<size;++i)if(src[i]!=p[i])return false;
    return valid(p,id,hz);
}
inline uint16_t overload_count(volatile uint8_t* b,size_t extent,w::Identity id){
    if(!b||extent!=512||!id.epoch||!id.transaction)return 0;
    const auto* src=b+w::window_offset+w::request_offset;
    if(src[0]!=0xa9)return 0;
    uint8_t p[size];w::shared_barrier();
    for(size_t i=0;i<size;++i)p[i]=src[i];
    w::shared_barrier();
    for(size_t i=0;i<size;++i)if(src[i]!=p[i])return 0;
    const uint32_t count=w::get32(p+20);
    if(!count||count>2048||p[1]!='N'||p[2]!='O'||p[3]!=1||p[4]!=1||w::get32(p+8)!=id.transaction||w::get64(p+12)!=id.epoch||w::get32(p+60)!=w::checksum(p+1,59))return 0;
    w::SharedWindow wire(b,extent);uint8_t done[32];
    return wire.snapshot(w::Kind::Completion,id,done,sizeof done)&&done[24]==uint8_t(w::Status::NoData)?uint16_t(count):0;
}
}
