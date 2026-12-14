// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "f12_native_mailbox.hpp"
#include "f12_ipc_payload.hpp"
// Separate stream snapshot contract: only copied after the synchronous IPC
// command has returned. M4 never writes this slot from a stream IRQ/service.
// It reuses the finite mailbox storage only while its finite producer is idle.
namespace neptun::f12::stream_wire {
enum class State:uint8_t {Running=1,Stopped=2,Fault=3,RetiredFault=4};
// Diagnostic only: bits retain the original fault and failed cleanup proofs.
// No bit is an authorization to release or restart either peripheral.
enum Fault:uint8_t {AudioStart=1,RxStart=2,CoreStart=4,RxService=8,AudioService=16,CoreService=32,RxRetire=64,AudioRetire=128};
struct Report {State state=State::Fault;uint32_t session=0,sequence=0,gaps=0,clips=0,underruns=0,blocks=0,age=0,audio_blocks=0;uint16_t peak=0;uint8_t faults=0;Features feature{};};
inline bool valid(const Report& r){
    const bool retired_fault=r.state==State::RetiredFault;
    if(!r.session||uint8_t(r.state)<1||uint8_t(r.state)>4||
       ((r.state==State::Fault||retired_fault)!=(r.faults!=0))||
       (retired_fault&&(r.faults&(RxRetire|AudioRetire))))return false;
    if(!r.sequence)return r.feature.scope.count==0&&!r.peak&&!r.age;
    constexpr uint32_t limit=uint32_t(max_envelope)*max_envelope;
    if(r.state!=State::Running||r.feature.sequence!=r.sequence||r.feature.scope.count!=1536u||
        r.feature.scope.bins!=scope_bins||r.peak>32768u||uint64_t(r.feature.components.dc_q8)+r.feature.components.ac_q8>uint64_t(limit)+1u)return false;
    for(const auto& b:r.feature.scope.trace)if(b.lo>b.hi||b.hi>max_envelope)return false;
    return true;
}
inline bool encode(const Report& r,native::Frame& f){
    if(!valid(r))return false;
    auto* p=f.payload;for(unsigned i=0;i<native::body_bytes;++i)p[i]=0;
    p[0]='S';p[1]='1';p[2]=3;p[3]=uint8_t(r.state);
    ipc::put32(p+4,r.session);ipc::put32(p+8,r.sequence);
    ipc::put32(p+12,r.gaps);ipc::put32(p+16,r.clips);ipc::put32(p+20,r.underruns);
    ipc::put32(p+24,r.blocks);ipc::put32(p+28,r.age);ipc::put32(p+44,r.audio_blocks);
    if(r.sequence){
        ipc::put32(p+32,r.feature.components.dc_q8);ipc::put32(p+36,r.feature.components.ac_q8);
        ipc::put16(p+40,r.feature.scope.count);ipc::put16(p+42,r.peak);
        for(unsigned j=0;j<scope_bins;++j){const uint32_t v=uint32_t(r.feature.scope.trace[j].lo)|(uint32_t(r.feature.scope.trace[j].hi)<<12);p[48+3*j]=uint8_t(v);p[49+3*j]=uint8_t(v>>8);p[50+3*j]=uint8_t(v>>16);}
    }
    auto* d=f.descriptor;d[0]='S';d[1]='D';d[2]=3;d[3]=r.faults;
    ipc::put32(d+4,r.session);ipc::put32(d+8,r.sequence);ipc::put32(d+12,ipc::digest(p,native::body_bytes));ipc::put32(d+16,~r.session);ipc::put32(d+20,ipc::digest(d,20));return true;
}
inline bool decode(const native::Frame& f,uint32_t session,Report& r){
    const auto* d=f.descriptor;const auto* p=f.payload;
    if(!session||d[0]!='S'||d[1]!='D'||d[2]!=3||ipc::get32(d+4)!=session||ipc::get32(d+16)!=~session||ipc::get32(d+20)!=ipc::digest(d,20)||ipc::get32(d+12)!=ipc::digest(p,native::body_bytes)||p[0]!='S'||p[1]!='1'||p[2]!=3||ipc::get32(p+4)!=session||ipc::get32(p+8)!=ipc::get32(d+8))return false;
    // Private scratch may be modified on rejection; the caller invalidates it.
    r.state=State(p[3]);r.faults=d[3];r.session=session;r.sequence=ipc::get32(p+8);r.gaps=ipc::get32(p+12);r.clips=ipc::get32(p+16);r.underruns=ipc::get32(p+20);r.blocks=ipc::get32(p+24);r.age=ipc::get32(p+28);r.audio_blocks=ipc::get32(p+44);r.peak=uint16_t(ipc::get16(p+42));
    auto& s=r.feature.scope;s.context={session,4000000u,0,max_envelope,0};s.first=0;s.count=uint16_t(ipc::get16(p+40));s.bins=r.sequence?scope_bins:0;s.timing={};r.feature.sequence=r.sequence;r.feature.components={ipc::get32(p+32),ipc::get32(p+36)};
    for(unsigned j=0;j<scope_bins;++j){const auto* b=p+48+3*j;const uint32_t v=uint32_t(b[0])|(uint32_t(b[1])<<8)|(uint32_t(b[2])<<16);s.trace[j]={uint16_t(v&4095u),uint16_t(v>>12)};}
    if(!r.sequence){for(unsigned i=32;i<44;++i)if(p[i])return false;for(unsigned i=48;i<native::body_bytes;++i)if(p[i])return false;}
    return valid(r);
}
inline bool read(const volatile native::Mailbox& box,uint32_t id,Report& out){
    if(box.frame.descriptor[0]!='S'||box.ack_sequence||box.ack_complement)return false;
    native::barrier();native::Frame f;
    for(unsigned i=0;i<native::desc_bytes;++i)f.descriptor[i]=box.frame.descriptor[i];
    for(unsigned i=0;i<native::body_bytes;++i)f.payload[i]=box.frame.payload[i];
    native::barrier();for(unsigned i=0;i<native::desc_bytes;++i)if(f.descriptor[i]!=box.frame.descriptor[i])return false;
    return decode(f,id,out);
}
}
