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
// Dialect 3: silent physical request or explicitly authorized reuse of
// an earlier physical transaction in the same session. Old dialects and
// their strict reserved-field checks remain unchanged.
// Dialect 4 is a silent physical two-block visit; never cached IQ.
NEPTUN_RX_SHARED inline bool read(volatile uint8_t* b,w::Identity id,uint8_t marker,uint16_t& delay,uint8_t& audio_mode,uint32_t& source,bool& muted,bool* solo=nullptr,bool* scan=nullptr){
    if(!b||!id.epoch||!id.transaction||marker!=request)return false;
    uint8_t r[bytes];
    if(!private_codec::snapshot(b+offset,r,bytes,marker))return false;
    const auto d=private_codec::get32(r+16);
    const auto mode=private_codec::get32(r+20);
    const auto origin=private_codec::get32(r+24);
    const bool pair=r[3]==4;
    const bool early=r[3]==5;
    const bool silent=r[3]==3||pair||early;
    if(r[0]!=request||r[1]!='N'||r[2]!='R'||
       (silent?(mode!=3||(pair&&(!solo||origin))||(early&&(!scan||origin))||(origin&&(origin>=id.transaction||d))):
           (origin||(mode?mode>2||r[3]!=2:r[3]!=1)))||
       private_codec::get32(r+4)!=id.transaction||private_codec::get64(r+8)!=id.epoch||
       d>200||private_codec::get32(r+28)!=private_codec::checksum(r+1,27))return false;
    delay=uint16_t(d);audio_mode=silent?0:uint8_t(mode);source=origin;muted=silent;
    if(solo)*solo=pair;
    if(scan)*scan=early;
    return true;
}
inline bool read(volatile uint8_t* b,w::Identity id,uint8_t marker,uint16_t& delay,uint8_t& audio_mode){
    uint32_t source=0;bool muted=false;
    return read(b,id,marker,delay,audio_mode,source,muted)&&!source&&!muted;
}
inline bool read(volatile uint8_t* b,w::Identity id,uint8_t marker,uint16_t& delay){
    uint8_t audio_mode=0;return read(b,id,marker,delay,audio_mode)&&!audio_mode;
}
NEPTUN_RX_SHARED inline bool publish(volatile uint8_t* b,w::Identity id,uint16_t delay,uint8_t audio_mode=0,
                                     uint32_t source=0,bool muted=false,bool solo=false,bool scan=false){
    if(!b||!id.epoch||!id.transaction||delay>200||audio_mode>2||
       (muted&&audio_mode)||(solo&&(!muted||source))||(scan&&(!muted||source||solo))||
       (source&&(!muted||source>=id.transaction||delay)))return false;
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
    r[0]=request;r[1]='N';r[2]='R';r[3]=scan?5:solo?4:muted?3:audio_mode?2:1;
    private_codec::put32(r+4,id.transaction);private_codec::put64(r+8,id.epoch);
    private_codec::put32(r+16,delay);private_codec::put32(r+20,muted?3:audio_mode);private_codec::put32(r+24,source);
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
