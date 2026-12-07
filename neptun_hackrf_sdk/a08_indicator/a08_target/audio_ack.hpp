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
    private_codec::put32(p+8,id.transaction);private_codec::put64(p+12,id.epoch);private_codec::put32(p+20,hz);
    private_codec::put32(p+60,private_codec::checksum(p+1,59));p[0]=committed;
}
inline bool valid(const uint8_t (&p)[size],w::Identity id,uint32_t hz){
    if(!id.epoch||!id.transaction||hz<100||hz>4000||p[0]!=committed||
       p[4]!=1||!private_codec::retired_header(p,id,'T')||private_codec::get32(p+20)!=hz)return false;
    for(size_t i=5;i<8;++i)if(p[i])return false;
    for(size_t i=24;i<60;++i)if(p[i])return false;
    return true;
}
// A completed capture may already have retired its request into a checked
// diagnostic record. Neither path authorizes sound on NoData or wrong identity.
inline bool tone_ready(volatile uint8_t* b,size_t extent,w::Identity id){
    if(!b||extent!=512||!id.epoch||!id.transaction)return false;
    w::SharedWindow wire(b,extent);
    uint8_t status=0,request[64];
    if(!rf_diag::completion_status(wire,id,status)||status!=uint8_t(w::Status::Complete))return false;
    if(wire.snapshot(w::Kind::Request,id,request,sizeof request))return true;
    // Same serialized retired record, no second completion snapshot.
    rf_diag::Stats raw{};
    return rf_diag::read_slot(b,extent,0xaa,request)&&rf_diag::decode_stats(request,id,raw)&&!raw.rails;
}
inline bool publish(volatile uint8_t* b,size_t extent,w::Identity id,uint32_t hz,bool ok,bool overload=false){
    if(!b||extent!=512||!id.epoch||!id.transaction)return false;
    if(overload){
        w::SharedWindow wire(b,extent);
        uint8_t old[64],status=0;
        if(!wire.snapshot(w::Kind::Request,id,old,sizeof old)||
           !rf_diag::completion_status(wire,id,status)||
           status!=uint8_t(w::Status::NoData))return false;
    }else if(!tone_ready(b,extent,id))return false;
    uint8_t p[size];encode(p,id,hz,ok);
    if(overload){if(!hz||hz>2048)return false;p[2]='O';private_codec::put32(p+60,private_codec::checksum(p+1,59));p[0]=0xa9;}
    rf_diag::write_slot(b,p);return true;
}
inline bool collect(volatile uint8_t* b,size_t extent,w::Identity id,uint32_t hz){
    uint8_t p[size];return rf_diag::read_slot(b,extent,committed,p)&&valid(p,id,hz);
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline uint16_t decode_overload(const uint8_t (&p)[size],w::Identity id){
    if(!id.epoch||!id.transaction||p[0]!=0xa9)return 0;
    const uint32_t count=private_codec::get32(p+20);
    if(!count||count>2048||p[4]!=1||!private_codec::retired_header(p,id,'O'))return 0;
    return uint16_t(count);
}
inline uint16_t overload_count(volatile uint8_t* b,size_t extent,w::Identity id){
    uint8_t p[size],status=0;
    if(!rf_diag::read_slot(b,extent,0xa9,p))return 0;
    const uint16_t count=decode_overload(p,id);
    w::SharedWindow wire(b,extent);
    return count&&rf_diag::completion_status(wire,id,status)&&status==uint8_t(w::Status::NoData)?count:0;
}
// One immutable, checked diagnostic snapshot before any AUDIO command can
// replace the retired request slot. Marker is a hint; full snapshot and
// header, identity, checksum, status and field validation remain mandatory.
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline uint16_t collect_measurement(volatile uint8_t* b,size_t extent,w::Identity id,uint32_t rate,rf_diag::Stats& raw){
    raw.rate=0;
    if(!b||extent!=512||!id.epoch||!id.transaction)return 0;
    const uint8_t marker=b[w::window_offset+w::request_offset];
    if(marker!=0xaa&&marker!=0xa9)return 0;
    w::SharedWindow wire(b,extent);
    uint8_t status=0,p[size];
    if(!rf_diag::completion_status(wire,id,status)||
       (status!=uint8_t(w::Status::Complete)&&status!=uint8_t(w::Status::NoData))||
       !rf_diag::read_slot(b,extent,marker,p))return 0;
    if(marker==0xa9)return status==uint8_t(w::Status::NoData)?decode_overload(p,id):0;
    if(!rf_diag::decode_stats(p,id,raw)||raw.rate!=rate){raw.rate=0;return 0;}
    return uint16_t(raw.rails);
}
}
