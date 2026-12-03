// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
// Included after spectrum_wire.hpp. Single writer, serialized requests.
namespace neptun_rx_result {
constexpr unsigned offset=416, bytes=16;
static_assert(neptun_spectrum::offset+neptun_spectrum::packet_size<=offset,"spectrum overlap");
static_assert(offset+bytes<=neptun_spectrum::offset+neptun_spectrum::area,"wire bounds");
enum class Status : uint8_t { Invalid=0, Complete=1, NoData=2, DmaError=3, Fault=4 };
inline bool quiescent(Status s) {
    return s==Status::Complete||s==Status::NoData||s==Status::DmaError;
}
inline void publish(volatile uint8_t* b,uint32_t seq,Status s) {
    auto p=b+offset;
    const uint8_t v=static_cast<uint8_t>(s);
    if(!seq||v<1||v>4)return;
    p[0]=0;
    neptun_spectrum::barrier();
    p[1]=0x52;p[2]=0x58;p[3]=2;
    neptun_spectrum::put32(p+4,seq);
    neptun_spectrum::put32(p+8,~seq);
    p[12]=v;p[13]=static_cast<uint8_t>(v^0xffu);p[14]=0;p[15]=0;
    neptun_spectrum::barrier();
    p[0]=0xa5;
    neptun_spectrum::barrier();
}
inline Status read(const volatile uint8_t* b,uint32_t expected) {
    const auto p=b+offset;
    if(!expected||p[0]!=0xa5)return Status::Invalid;
    neptun_spectrum::barrier();
    const uint8_t v=p[12];
    const uint32_t seq=neptun_spectrum::get32(p+4);
    const bool valid=p[1]==0x52&&p[2]==0x58&&p[3]==2&&seq==expected&&
        neptun_spectrum::get32(p+8)==~seq&&v>=1&&v<=4&&
        p[13]==static_cast<uint8_t>(v^0xffu)&&p[14]==0&&p[15]==0;
    neptun_spectrum::barrier();
    return valid&&p[0]==0xa5?static_cast<Status>(v):Status::Invalid;
}
inline void clear_owned(volatile uint8_t* b) {
    for(unsigned i=0;i<neptun_spectrum::area;++i)b[neptun_spectrum::offset+i]=0;
    neptun_spectrum::barrier();
}
}
