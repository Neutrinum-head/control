// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "profile_reader.hpp"
namespace neptun_snapshot {
constexpr unsigned header=8, record=144, bins=128, trailer=4;
constexpr size_t size_for(unsigned n){return header+record*n+trailer;}
inline uint64_t u64(const uint8_t* p){
    uint64_t v=0;for(unsigned i=0;i<8;++i)v|=uint64_t(p[i])<<(8*i);return v;
}
inline uint32_t u32(const uint8_t* p){
    uint32_t v=0;for(unsigned i=0;i<4;++i)v|=uint32_t(p[i])<<(8*i);return v;
}
inline uint32_t checksum(const uint8_t* p,size_t n){
    uint32_t h=2166136261u;for(size_t i=0;i<n;++i)h=(h^p[i])*16777619u;return h;
}
inline const uint8_t* bars_at(const uint8_t* p,unsigned i){return p+header+i*record+16;}
inline bool validate(const uint8_t* p,size_t n,const neptun_profile::Profile& profile){
    if(!p||!profile.count||profile.count>neptun_profile::max_bands||n!=size_for(profile.count))return false;
    if(p[0]!='N'||p[1]!='S'||p[2]!='P'||p[3]!='1'||p[4]!=profile.count||p[5]||p[6]||p[7])return false;
    if(checksum(p,n-trailer)!=u32(p+n-trailer))return false;
    for(unsigned i=0;i<profile.count;++i){
        const uint8_t* q=p+header+i*record;
        if(profile.bands[i].start>=profile.bands[i].stop||u64(q)!=profile.bands[i].start||u64(q+8)!=profile.bands[i].stop)return false;
        for(unsigned k=0;k<bins;++k)if(q[16+k]>80)return false;
    }
    return true;
}
}
