// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "audio_ack.hpp"
// Private serialized playback command after M0 accepts the retired result.
// No additional shared memory, new SDK message type or CORE ABI change.
namespace neptun_indicator::pcm_control {
namespace w=neptun_ipc;
constexpr uint8_t request=0xae,ack=0xaf;
constexpr unsigned max_frames=240;
inline bool pending(const volatile uint8_t* b){
    return b&&b[w::window_offset+w::request_offset]==request;
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool receive(volatile uint8_t* b,size_t extent,w::Identity id,uint8_t marker,uint8_t& mode,unsigned& frames){
#if defined(NEPTUN_RF_CAL_ROLE)
    uint8_t p[64],status=0;
    if(!b||extent!=512||!w::valid(id)||(marker!=request&&marker!=ack))return false;
    w::SharedWindow wire(b,extent);
    if(!rf_diag::completion_status(wire,id,status)||status!=uint8_t(w::Status::Complete)||
       !rf_diag::read_slot(b,extent,marker,p)||!private_codec::retired_header(p,id,'P')||
       p[4]<1||p[4]>2||p[5]>max_frames||(marker==request&&p[5])||p[6]||p[7])return false;
    for(unsigned i=20;i<60;++i)if(p[i])return false;
    mode=p[4];frames=p[5];return true;
#else
    uint8_t p[64];
    if((marker!=request&&marker!=ack)||
       !rf_diag::read_control(b,extent,id,marker,'P',true,p)||
       p[4]<1||p[4]>2||p[5]>max_frames||(marker==request&&p[5]))return false;
    mode=p[4];frames=p[5];return true;
#endif
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool send(volatile uint8_t* b,size_t extent,w::Identity id,uint8_t marker,uint8_t mode,unsigned frames=0){
#if defined(NEPTUN_RF_CAL_ROLE)
    if(!b||extent!=512||!w::valid(id)||mode<1||mode>2||frames>max_frames)return false;
    if(marker==request){
        if(frames||!audio_ack::tone_ready(b,extent,id))return false;
    }else if(marker==ack){
        uint8_t prior=0;unsigned ignored=0;
        if(!receive(b,extent,id,request,prior,ignored)||prior!=mode)return false;
    }else return false;
    uint8_t p[64];for(unsigned i=0;i<64;++i)p[i]=0;
    p[0]=marker;p[1]='N';p[2]='P';p[3]=1;p[4]=mode;p[5]=uint8_t(frames);
    private_codec::put32(p+8,id.transaction);private_codec::put64(p+12,id.epoch);
    private_codec::put32(p+60,private_codec::checksum(p+1,59));rf_diag::write_slot(b,p);return true;
#else
    if(!b||extent!=512||!w::valid(id)||mode<1||mode>2||frames>max_frames)return false;
    if(marker==request){
        if(frames||!audio_ack::tone_ready(b,extent,id))return false;
    }else if(marker==ack){
        uint8_t prior=0;unsigned ignored=0;
        if(!receive(b,extent,id,request,prior,ignored)||prior!=mode)return false;
    }else return false;
    rf_diag::write_control(b,id,marker,'P',mode,uint8_t(frames));return true;
#endif
}
}
