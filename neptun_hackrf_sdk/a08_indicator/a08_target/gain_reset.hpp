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
    w::SharedWindow wire(b,extent);uint8_t done[32];
    return wire.snapshot(w::Kind::Completion,id,done,sizeof done)&&done[24]!=uint8_t(w::Status::Fault);
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool send(volatile uint8_t* b,size_t extent,w::Identity id,unsigned index,uint8_t marker){
    if(index>=8||(marker!=request&&marker!=ack)||!retired(b,extent,id))return false;
    uint8_t p[64];for(unsigned i=0;i<64;++i)p[i]=0;
    p[0]=marker;p[1]='N';p[2]='G';p[3]=1;p[4]=uint8_t(index);
    w::put32(p+8,id.transaction);w::put64(p+12,id.epoch);
    w::put32(p+60,w::checksum(p+1,59));
    rf_diag::write_slot(b,p);return true;
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool receive(volatile uint8_t* b,size_t extent,w::Identity id,uint8_t marker,unsigned& index){
    uint8_t p[64];
    if((marker!=request&&marker!=ack)||!retired(b,extent,id)||!rf_diag::read_slot(b,extent,marker,p)||
       p[1]!='N'||p[2]!='G'||p[3]!=1||p[4]>=8||
       w::get32(p+8)!=id.transaction||w::get64(p+12)!=id.epoch||
       w::get32(p+60)!=w::checksum(p+1,59))return false;
    for(unsigned i=5;i<8;++i)if(p[i])return false;
    for(unsigned i=20;i<60;++i)if(p[i])return false;
    index=p[4];return true;
}
}
