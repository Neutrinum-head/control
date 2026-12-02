// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
// Included after spectrum_wire.hpp. A single cold-only result, immutable after commit.
// Physical results are not inferred from a spectrum frame alone.
namespace neptun_rx_result {
constexpr unsigned offset=416, bytes=8;
static_assert(neptun_spectrum::offset+neptun_spectrum::packet_size<=offset,"spectrum overlap");
static_assert(offset+bytes<=neptun_spectrum::offset+neptun_spectrum::area,"wire bounds");
enum class Status : uint8_t { Invalid=0, Complete=1, NoData=2, DmaError=3, Fault=4 };
inline bool quiescent(Status s) {
    return s==Status::Complete||s==Status::NoData||s==Status::DmaError;
}
inline void publish(volatile uint8_t* b,Status s) {
    auto p=b+offset;
    const uint8_t v=static_cast<uint8_t>(s);
    if(v<1||v>4)return;
    p[0]=0;
    neptun_spectrum::barrier();
    p[1]=0x52;p[2]=0x58;p[3]=1; // RX, wire version 1
    p[4]=1; // sole session after cold boot
    p[5]=v;p[6]=static_cast<uint8_t>(v^0xffu);p[7]=0;
    neptun_spectrum::barrier();
    p[0]=0xa5;
    neptun_spectrum::barrier();
}
inline Status read(const volatile uint8_t* b) {
    const auto p=b+offset;
    if(p[0]!=0xa5)return Status::Invalid;
    neptun_spectrum::barrier();
    const uint8_t v=p[5];
    const bool valid=p[1]==0x52&&p[2]==0x58&&p[3]==1&&p[4]==1&&
        v>=1&&v<=4&&p[6]==static_cast<uint8_t>(v^0xffu)&&p[7]==0;
    neptun_spectrum::barrier();
    return valid&&p[0]==0xa5?static_cast<Status>(v):Status::Invalid;
}
}
