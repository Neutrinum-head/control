// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rf_diag.hpp"
// Private command in a retired CORE request slot, never during Pending.
// Caller must independently establish transport and physical quiescence.
namespace neptun_indicator::gain_reset {
namespace w=neptun_ipc;
constexpr uint8_t request=0xab,ack=0xac;
inline bool pending(volatile uint8_t* b){return b[w::window_offset+w::request_offset]==request;}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool retired(volatile uint8_t* b,size_t extent,w::Identity id){
    w::SharedWindow wire(b,extent);uint8_t status=0;
    return rf_diag::completion_status(wire,id,status)&&status!=uint8_t(w::Status::Fault);
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool send(volatile uint8_t* b,size_t extent,w::Identity id,unsigned index,uint8_t marker){
    if(index>=8||(marker!=request&&marker!=ack)||!retired(b,extent,id))return false;
#if defined(NEPTUN_RF_CAL_ROLE)
    uint8_t p[64];for(unsigned i=0;i<64;++i)p[i]=0;
    p[0]=marker;p[1]='N';p[2]='G';p[3]=1;p[4]=uint8_t(index);
    private_codec::put32(p+8,id.transaction);private_codec::put64(p+12,id.epoch);
    private_codec::put32(p+60,private_codec::checksum(p+1,59));
    rf_diag::write_slot(b,p);
#else
    rf_diag::write_control(b,id,marker,'G',uint8_t(index),0);
#endif
    return true;
}
#if defined(__ARM_ARCH_6M__) && defined(NEPTUN_RF_CAL_ROLE)
__attribute__((noipa))
#endif
inline bool receive(volatile uint8_t* b,size_t extent,w::Identity id,uint8_t marker,unsigned& index){
#if defined(NEPTUN_RF_CAL_ROLE)
    uint8_t p[64];
    if((marker!=request&&marker!=ack)||!retired(b,extent,id)||!rf_diag::read_slot(b,extent,marker,p)||
       p[4]>=8||!private_codec::retired_header(p,id,'G'))return false;
    for(unsigned i=5;i<8;++i)if(p[i])return false;
    for(unsigned i=20;i<60;++i)if(p[i])return false;
    index=p[4];return true;
#else
    const unsigned result=rf_diag::read_command(b,extent,id,marker,false);
    if(!result)return false;
    index=result-1u;return true;
#endif
}
}
