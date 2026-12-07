// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "profile_editor.hpp"
#include "profile_setup_wire.hpp"
namespace neptun_indicator::profile_storage {
namespace pe=profiles;
namespace ps=profile_setup;
namespace w=neptun_ipc;
constexpr size_t header_bytes=64, entry_bytes=300;
constexpr int64_t lo=0,hi=7000000000LL;
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool header(uint8_t (&b)[header_bytes],const pe::Profile& p){
    if(p.count>UINT32_MAX||!pe::valid(p,lo,hi))return false;
    std::memset(b,0,sizeof b);
    b[0]='N';b[1]='I';b[2]='P';b[3]=1;
    private_codec::put32(b+4,uint32_t(p.count));private_codec::put64(b+8,p.generation);private_codec::put64(b+16,p.revision);
    std::memcpy(b+24,p.name.bytes,32);b[56]=p.name.length;
    private_codec::put32(b+60,private_codec::checksum(b,60));return true;
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool read_header(const uint8_t (&b)[header_bytes],pe::Profile& p){
    if(b[0]!='N'||b[1]!='I'||b[2]!='P'||b[3]!=1||b[57]||b[58]||b[59]||
       private_codec::get32(b+60)!=private_codec::checksum(b,60)||private_codec::get32(b+4)>p.capacity)return false;
    p.count=private_codec::get32(b+4);p.generation=private_codec::get64(b+8);p.revision=private_codec::get64(b+16);
    std::memcpy(p.name.bytes,b+24,32);p.name.length=b[56];
    return p.generation&&p.revision&&p.name.valid()&&pe::buffer_ok(p.entries,p.capacity);
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool entry(uint8_t (&b)[entry_bytes],const pe::Profile& p,size_t j){
    const auto& e=p.entries[j];uint8_t packet[ps::bytes];
    if(!ps::encode(packet,{p.revision,uint32_t(j),uint32_t(p.count),false,e.rf},e.settings,lo,hi))return false;
    std::memcpy(b,packet,sizeof packet);
    std::memcpy(b+256,e.name.bytes,32);
    b[288]=e.name.length;b[289]=e.enabled;b[290]=e.lna;b[291]=e.vga;b[292]=e.amp;
    b[293]=uint8_t(e.settle_ms);b[294]=uint8_t(e.settle_ms>>8);b[295]=0;
    private_codec::put32(b+296,private_codec::checksum(b,296));return true;
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool read_entry(const uint8_t (&b)[entry_bytes],pe::Profile& p,size_t j){
    if(b[289]>1||b[292]>1||b[295]||private_codec::get32(b+296)!=private_codec::checksum(b,296))return false;
    uint8_t packet[ps::bytes];std::memcpy(packet,b,sizeof packet);
    auto& e=p.entries[j];
    e.rf=ps::identity(packet).rf;
    if(!ps::decode(packet,{p.revision,uint32_t(j),uint32_t(p.count),false,e.rf},e.settings,lo,hi))return false;
    std::memcpy(e.name.bytes,b+256,32);e.name.length=b[288];
    e.enabled=b[289]!=0;e.lna=b[290];e.vga=b[291];e.amp=b[292]!=0;
    e.settle_ms=uint16_t(b[293]|uint16_t(b[294])<<8);
    return e.name.valid()&&pe::valid_gain(e)&&e.settings.profile_generation==p.generation;
}
using Read=bool(*)(void*,uint8_t*,size_t);
using Write=bool(*)(void*,const uint8_t*,size_t);
inline uint32_t combine(uint32_t a,uint32_t b){return (a^b)*16777619u;}
inline bool encode(const pe::Profile& p,void* ctx,Write write,uint32_t& digest){
    uint8_t h[header_bytes],b[entry_bytes];
    if(!header(h,p)||!write(ctx,h,sizeof h))return false;
    digest=private_codec::checksum(h,sizeof h);
    for(size_t j=0;j<p.count;++j){
        if(!entry(b,p,j)||!write(ctx,b,sizeof b))return false;
        digest=combine(digest,private_codec::get32(b+296));
    }
    return true;
}
// Caller supplies scratch entries. Never decode into the active profile.
inline bool decode(pe::Profile& p,uint64_t size,void* ctx,Read read,uint32_t& digest){
    uint8_t h[header_bytes],b[entry_bytes];
    if(size<header_bytes||!read(ctx,h,sizeof h)||!read_header(h,p)||
       size!=header_bytes+uint64_t(p.count)*entry_bytes)return false;
    digest=private_codec::checksum(h,sizeof h);
    for(size_t j=0;j<p.count;++j){
        if(!read(ctx,b,sizeof b)||!read_entry(b,p,j))return false;
        digest=combine(digest,private_codec::get32(b+296));
    }
    return pe::valid(p,lo,hi);
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline void adopt(pe::Profile& active,const pe::Profile& scratch){
    for(size_t j=0;j<scratch.count;++j)active.entries[j]=scratch.entries[j];
    active.name=scratch.name;active.generation=scratch.generation;
    active.revision=scratch.revision;active.count=scratch.count;
}
}
