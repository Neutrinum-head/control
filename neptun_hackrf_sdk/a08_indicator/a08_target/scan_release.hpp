// SPDX-License-Identifier: GPL-2.0-or-later
// Private early proof; calls alone do not authorize a tuner or DMA.
#pragma once
#include "private_codec.hpp"
namespace scan_release_probe {
namespace w=neptun_ipc;
namespace c=neptun_indicator::private_codec;
constexpr unsigned offset=w::window_offset+w::completion_offset;
constexpr unsigned bytes=w::completion_bytes;
constexpr uint8_t marker=0xb2;
static_assert(offset==480&&bytes==32&&offset+bytes==512);
struct PhysicalProof {bool last_block, dma_quiet, owner_valid;};
inline bool encode(uint8_t (&p)[bytes], w::Identity id,uint64_t channel,PhysicalProof proof){
    if(!w::valid(id)||!channel||!proof.last_block||!proof.dma_quiet||!proof.owner_valid)return false;
    for(auto& v:p)v=0;
    p[0]=marker;p[1]='N';p[2]='Q';p[3]=1;
    c::put32(p+4,id.transaction);c::put64(p+8,id.epoch);c::put64(p+16,channel);
    c::put32(p+24,7);c::put32(p+28,c::checksum(p+1,27));return true;
}
inline bool check(const uint8_t (&p)[bytes],w::Identity id,uint64_t channel){
    return w::valid(id)&&channel&&p[0]==marker&&p[1]=='N'&&p[2]=='Q'&&p[3]==1&&
      c::get32(p+4)==id.transaction&&c::get64(p+8)==id.epoch&&c::get64(p+16)==channel&&
      c::get32(p+24)==7&&c::get32(p+28)==c::checksum(p+1,27);
}
inline bool read(const volatile uint8_t* b,size_t extent,w::Identity id,uint64_t channel){
    uint8_t p[bytes];return b&&extent==512&&c::snapshot(b+offset,p,bytes,marker)&&check(p,id,channel);
}
// Separate phase; final w::Completion has an independent marker/type/digest.
// No CORE snapshot for Completion may overlap its writer before the regular
// retirement signal. Private reader uses the marker-stable snapshot and never writes.
}
