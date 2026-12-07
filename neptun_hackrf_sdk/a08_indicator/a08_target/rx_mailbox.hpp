// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "private_codec.hpp"
namespace neptun_indicator::rx_mailbox {
namespace w=neptun_ipc;
// INDICATOR-private, after all setup ACKs have been cleared. Not CORE IPC
// or NIP. Single owner per direction; only M0 clears a retired record.
constexpr unsigned offset=256,bytes=24;
constexpr uint8_t request=0xb1,done=0xb2;
#if defined(__ARM_ARCH_6M__)
#define NEPTUN_RX_SHARED __attribute__((noipa))
#else
#define NEPTUN_RX_SHARED
#endif
NEPTUN_RX_SHARED inline bool read(volatile uint8_t* b,w::Identity id,uint8_t marker,uint16_t& delay){
    if(!b||!id.epoch||!id.transaction)return false;
    auto* p=b+offset;if(p[0]!=marker)return false;
    w::shared_barrier();
    uint8_t r[bytes];for(unsigned i=0;i<bytes;++i)r[i]=p[i];
    w::shared_barrier();
    for(unsigned i=0;i<bytes;++i)if(r[i]!=p[i])return false;
    const auto d=private_codec::get32(r+16);
    if(r[0]!=marker||r[1]!='N'||r[2]!='R'||r[3]!=1||
       private_codec::get32(r+4)!=id.transaction||private_codec::get64(r+8)!=id.epoch||
       d>200||private_codec::get32(r+20)!=private_codec::checksum(r+1,19))return false;
    delay=uint16_t(d);return true;
}
NEPTUN_RX_SHARED inline bool publish(volatile uint8_t* b,w::Identity id,uint16_t delay){
    if(!b||!id.epoch||!id.transaction||delay>200)return false;
    auto* p=b+offset;
    for(unsigned i=0;i<bytes;++i)if(p[i])return false;
    uint8_t r[bytes];r[0]=request;r[1]='N';r[2]='R';r[3]=1;
    private_codec::put32(r+4,id.transaction);private_codec::put64(r+8,id.epoch);
    private_codec::put32(r+16,delay);private_codec::put32(r+20,private_codec::checksum(r+1,19));
    for(unsigned i=1;i<bytes;++i)p[i]=r[i];
    w::shared_barrier();p[0]=request;w::shared_barrier();return true;
}
NEPTUN_RX_SHARED inline bool finish(volatile uint8_t* b,w::Identity id){
    uint16_t delay;
    if(!read(b,id,request,delay))return false;
    w::shared_barrier();b[offset]=done;w::shared_barrier();return true;
}
NEPTUN_RX_SHARED inline bool clear(volatile uint8_t* b,w::Identity id){
    uint16_t delay;if(!read(b,id,done,delay))return false;
    b[offset]=0;w::shared_barrier();
    for(unsigned i=1;i<bytes;++i)b[offset+i]=0;
    w::shared_barrier();return true;
}
#undef NEPTUN_RX_SHARED
}
