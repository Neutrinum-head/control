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
// Compact modes: SND 1, muted 3, solo 4, scan 5. Removed ACT/MIX dialect 2 rejects.
// Existing public test adapters remain source-compatible.
NEPTUN_RX_SHARED inline bool read_mode(volatile uint8_t* b,w::Identity id,uint8_t marker,uint16_t& delay,uint8_t& kind,uint32_t& source){
    if(!b||!w::valid(id)||marker!=request)return false;
    uint8_t r[bytes];
    if(!private_codec::snapshot(b+offset,r,bytes,marker))return false;
    const auto d=private_codec::get32(r+16),mode=private_codec::get32(r+20),origin=private_codec::get32(r+24);
    // D16 packs the applied Fs index in the protected dialect byte.
    const uint8_t dialect=r[3]&7u;
    if(r[0]!=request||r[1]!='N'||r[2]!='R'||r[3]>=24||dialect<1||dialect==2||dialect>5||
       mode!=(dialect>=3?3u:0u)||
       (origin&&(dialect!=3||origin>=id.transaction||d))||
       private_codec::get32(r+4)!=id.transaction||private_codec::get64(r+8)!=id.epoch||
       d>200||private_codec::get32(r+28)!=private_codec::checksum(r+1,27))return false;
    delay=uint16_t(d);kind=r[3];source=origin;return true;
}
inline bool read(volatile uint8_t* b,w::Identity id,uint8_t marker,uint16_t& delay,uint8_t& audio_mode,uint32_t& source,bool& muted,bool* solo=nullptr,bool* scan=nullptr){
    uint8_t kind=0;uint16_t wait=0;uint32_t origin=0;
    if(!read_mode(b,id,marker,wait,kind,origin)||kind>=8||(kind==4&&!solo)||(kind==5&&!scan))return false;
    delay=wait;source=origin;muted=kind>=3;audio_mode=0;
    if(solo)*solo=kind==4;
    if(scan)*scan=kind==5;
    return true;
}
inline bool read(volatile uint8_t* b,w::Identity id,uint8_t marker,uint16_t& delay,uint8_t& audio_mode){
    uint32_t source=0;bool muted=false;
    return read(b,id,marker,delay,audio_mode,source,muted)&&!source&&!muted;
}
inline bool read(volatile uint8_t* b,w::Identity id,uint8_t marker,uint16_t& delay){
    uint8_t audio_mode=0;return read(b,id,marker,delay,audio_mode)&&!audio_mode;
}
NEPTUN_RX_SHARED inline bool publish_mode(volatile uint8_t* b,w::Identity id,uint16_t delay,uint8_t kind,uint32_t source){
    const uint8_t packed=kind;kind&=7u;
    if(!b||!w::valid(id)||delay>200||packed>=24||kind<1||kind==2||kind>5||
       (source&&(kind!=3||source>=id.transaction||delay)))return false;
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
    r[0]=request;r[1]='N';r[2]='R';r[3]=packed;
    private_codec::put32(r+4,id.transaction);private_codec::put64(r+8,id.epoch);
    private_codec::put32(r+16,delay);private_codec::put32(r+20,kind>=3?3:0);private_codec::put32(r+24,source);
    private_codec::put32(r+28,private_codec::checksum(r+1,27));
    private_codec::publish(p,r,bytes);return true;
}
inline bool publish(volatile uint8_t* b,w::Identity id,uint16_t delay,uint8_t audio_mode=0,
                    uint32_t source=0,bool muted=false,bool solo=false,bool scan=false){
    if(audio_mode||(solo&&(!muted||source))||(scan&&(!muted||source||solo)))return false;
    return publish_mode(b,id,delay,scan?5:solo?4:muted?3:1,source);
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
