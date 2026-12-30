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
#if defined(__ARM_ARCH_7EM__) && !defined(NEPTUN_RF_CAL_ROLE)
__attribute__((noinline))
#endif
inline void encode(uint8_t (&p)[size],w::Identity id,uint32_t hz,bool ok){
#if defined(NEPTUN_RF_CAL_ROLE)
    for(size_t i=0;i<size;++i)p[i]=0;
    p[1]='N';p[2]='T';p[3]=1;p[4]=ok?1:2;
    private_codec::put32(p+8,id.transaction);private_codec::put64(p+12,id.epoch);private_codec::put32(p+20,hz);
    private_codec::put32(p+60,private_codec::checksum(p+1,59));p[0]=committed;
#else
    private_codec::encode_retired(p,id,committed,'T',ok?1:2,0,hz);
#endif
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
#if !defined(NEPTUN_RF_CAL_ROLE) && (defined(__ARM_ARCH_6M__) || defined(__ARM_ARCH_7EM__))
__attribute__((noipa))
#endif
inline bool tone_ready(volatile uint8_t* b,size_t extent,w::Identity id){
    if(!b||extent!=512||!id.epoch||!id.transaction)return false;
    w::SharedWindow wire(b,extent);
    uint8_t status=0,request[64];
    if(!rf_diag::completion_status(wire,id,status)||status!=uint8_t(w::Status::Complete))return false;
    if(wire.snapshot(w::Kind::Request,id,request,sizeof request))return true;
    // Only a valid Complete with either a clean ADC retirement or an
    // explicit empty retirement permits tone. Original request path retained.
    if(rf_diag::read_slot(b,extent,rf_diag::empty_marker,request))
        return rf_diag::empty_valid(request,id,status);
    rf_diag::Stats raw{};
    return rf_diag::read_slot(b,extent,0xaa,request)&&rf_diag::decode_stats(request,id,raw)&&
        rf_diag::status_matches(raw,status)&&!raw.rails;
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
#if !defined(NEPTUN_RF_CAL_ROLE)
// Only local work may overlap playback. Keep the final authorization
// immediately before publication. A failed transfer needs a negative ACK.
template<class Play>
inline bool play_and_publish(volatile uint8_t* b,size_t extent,w::Identity id,uint32_t hz,Play play){
    uint8_t frame[size];
    const bool drained=play([&]{encode(frame,id,hz,true);});
    if(!tone_ready(b,extent,id))return false;
    if(!drained)encode(frame,id,hz,false);
    rf_diag::write_slot(b,frame);
    return drained;
}
#endif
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
#if defined(__ARM_ARCH_6M__) && defined(NEPTUN_D16_LOCAL) && !defined(NEPTUN_RF_CAL_ROLE)
__attribute__((optimize("no-reorder-blocks")))
#endif
inline bool collect_retired(volatile uint8_t* b,size_t extent,w::Identity id,uint32_t rate,rf_diag::Stats& raw,uint16_t& rails,unsigned expected=0){
    raw.rate=0;rails=0;
    if(!b||extent!=512||!w::valid(id))return false;
    const uint8_t marker=b[w::window_offset+w::request_offset];
    if(marker!=0xaa&&marker!=0xa9&&marker!=rf_diag::empty_marker)return false;
    w::SharedWindow wire(b,extent);
    uint8_t status=0,p[size];
    if(!rf_diag::completion_status(wire,id,status)||status==uint8_t(w::Status::Fault)||
       !rf_diag::read_slot(b,extent,marker,p))return false;
    // expected=0 retains legacy and discard semantics. A native Complete
    // must carry a real diagnostic record and the exact planned coverage.
    if(expected&&status==uint8_t(w::Status::Complete)&&marker!=0xaa)return false;
    if(marker==rf_diag::empty_marker)return rf_diag::empty_valid(p,id,status);
    if(marker==0xa9){
        if(status!=uint8_t(w::Status::NoData))return false;
        rails=decode_overload(p,id);return rails!=0;
    }
    if((status!=uint8_t(w::Status::Complete)&&status!=uint8_t(w::Status::NoData))||
       !rf_diag::decode_stats(p,id,raw)||!rf_diag::status_matches(raw,status)){raw.rate=0;return false;}
    if(raw.rate!=rate){raw.rate=0;return !expected||status!=uint8_t(w::Status::Complete);}
    // status_matches already validates full, rail-free F1 Complete.
    if(expected&&(raw.coverage&255u)!=expected){raw.rate=0;return false;}
    rails=uint16_t(raw.rails);return true;
}
// Compatibility helper for the existing diagnostic-only HOST tests.
inline uint16_t collect_measurement(volatile uint8_t* b,size_t extent,w::Identity id,uint32_t rate,rf_diag::Stats& raw){
    uint16_t rails=0;
    return collect_retired(b,extent,id,rate,raw,rails)?rails:0;
}
}
