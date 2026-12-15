// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rf_diag.hpp"
namespace neptun_indicator::rx_mailbox {
namespace w=neptun_ipc;
// Phase multiplexing, confined to the negotiated CORE upper half.
// M0: current Request is committed, previous Completion has been consumed.
// M4: read delay before capture; producer overwrites this slot with its
// normal Completion. M4 then publishes a retired Request ONLY after
// physical quiescence. M0 does not trust notification alone.
constexpr unsigned offset=w::window_offset+w::completion_offset;
constexpr unsigned bytes=w::completion_bytes;
constexpr uint8_t request=0xb1;
static_assert(bytes==32&&offset==480&&offset+bytes==512,"CORE slot layout");
static_assert(w::window_offset+w::request_offset+w::request_bytes<=offset,"no Request overlap");
#if defined(__ARM_ARCH_6M__) || (defined(__ARM_ARCH_7EM__) && !defined(NEPTUN_RF_CAL_ROLE))
#define NEPTUN_RX_SHARED __attribute__((noipa))
#else
#define NEPTUN_RX_SHARED
#endif
#if defined(NEPTUN_RF_CAL_ROLE)
NEPTUN_RX_SHARED inline bool read(volatile uint8_t* b,w::Identity id,uint8_t marker,uint16_t& delay){
    if(!b||!id.epoch||!id.transaction||marker!=request)return false;
    uint8_t r[bytes];
    if(!private_codec::snapshot(b+offset,r,bytes,marker))return false;
    const auto d=private_codec::get32(r+16);
    if(r[0]!=request||r[1]!='N'||r[2]!='R'||r[3]!=1||
       private_codec::get32(r+4)!=id.transaction||private_codec::get64(r+8)!=id.epoch||
       d>200||private_codec::get32(r+20)||private_codec::get32(r+24)||
       private_codec::get32(r+28)!=private_codec::checksum(r+1,27))return false;
    delay=uint16_t(d);return true;
}
NEPTUN_RX_SHARED inline bool publish(volatile uint8_t* b,w::Identity id,uint16_t delay){
    if(!b||!id.epoch||!id.transaction||delay>200)return false;
    w::SharedWindow wire(b,512);
    uint8_t req[w::request_bytes];
    if(!wire.snapshot(w::Kind::Request,id,req,sizeof req))return false;
    auto* p=b+offset;
    uint8_t r[bytes];
    if(id.transaction==1){
        for(unsigned i=0;i<bytes;++i)if(p[i])return false;
    }else{
        if(!wire.snapshot(w::Kind::Completion,{id.epoch,id.transaction-1},r,sizeof r)||
           r[24]==uint8_t(w::Status::Fault))return false;
    }
    r[0]=request;r[1]='N';r[2]='R';r[3]=1;
    private_codec::put32(r+4,id.transaction);private_codec::put64(r+8,id.epoch);
    private_codec::put32(r+16,delay);private_codec::put32(r+20,0);private_codec::put32(r+24,0);
    private_codec::put32(r+28,private_codec::checksum(r+1,27));
    private_codec::publish(p,r,bytes);return true;
}
#else
NEPTUN_RX_SHARED inline bool read(volatile uint8_t* b,w::Identity id,uint8_t marker,uint16_t& delay,uint8_t& audio_mode){
    if(!b||!id.epoch||!id.transaction||marker!=request)return false;
    uint8_t r[bytes];
    if(!private_codec::snapshot(b+offset,r,bytes,marker))return false;
    const auto d=private_codec::get32(r+16);
    const auto mode=private_codec::get32(r+20);
    if(r[0]!=request||r[1]!='N'||r[2]!='R'||
       (mode?mode>2||r[3]!=2:r[3]!=1)||
       private_codec::get32(r+4)!=id.transaction||private_codec::get64(r+8)!=id.epoch||
       d>200||private_codec::get32(r+24)||
       private_codec::get32(r+28)!=private_codec::checksum(r+1,27))return false;
#if defined(NEPTUN_RF_CAL_ROLE)
    if(mode)return false;
#endif
    delay=uint16_t(d);audio_mode=uint8_t(mode);return true;
}
inline bool read(volatile uint8_t* b,w::Identity id,uint8_t marker,uint16_t& delay){
    uint8_t audio_mode=0;return read(b,id,marker,delay,audio_mode)&&!audio_mode;
}
NEPTUN_RX_SHARED inline bool publish(volatile uint8_t* b,w::Identity id,uint16_t delay,uint8_t audio_mode=0){
    if(!b||!id.epoch||!id.transaction||delay>200||audio_mode>2)return false;
#if defined(NEPTUN_RF_CAL_ROLE)
    if(audio_mode)return false;
#endif
    w::SharedWindow wire(b,512);
    uint8_t req[w::request_bytes];
    if(!wire.snapshot(w::Kind::Request,id,req,sizeof req))return false;
    auto* p=b+offset;
    uint8_t r[bytes];
    if(id.transaction==1){
        for(unsigned i=0;i<bytes;++i)if(p[i])return false;
    }else{
        if(!wire.snapshot(w::Kind::Completion,{id.epoch,id.transaction-1},r,sizeof r)||
           r[24]==uint8_t(w::Status::Fault))return false;
    }
    r[0]=request;r[1]='N';r[2]='R';r[3]=audio_mode?2:1;
    private_codec::put32(r+4,id.transaction);private_codec::put64(r+8,id.epoch);
    private_codec::put32(r+16,delay);private_codec::put32(r+20,audio_mode);private_codec::put32(r+24,0);
    private_codec::put32(r+28,private_codec::checksum(r+1,27));
    private_codec::publish(p,r,bytes);return true;
}
#endif
// Marker is only a wake-up hint. Full retirement and CORE validation follow.
inline bool done_hint(const volatile uint8_t* b){
    if(!b)return false;
    const auto marker=b[w::window_offset+w::request_offset];
    return marker==0xaa||marker==0xa9||marker==rf_diag::empty_marker;
}
#undef NEPTUN_RX_SHARED
}
