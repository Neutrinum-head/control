// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "local_format.hpp"
#if !defined(NEPTUN_RF_CAL_ROLE)
#include <cstring>
#include <type_traits>
#endif
namespace neptun_indicator::meter_render {
struct Frame {
    int16_t db[2];
    uint16_t rails,peaks;
    uint8_t count[2];
    bool available;
    uint8_t guard{};
};
inline bool equal(const Frame& a,const Frame& b){
#if !defined(NEPTUN_RF_CAL_ROLE)
    // No padding or alternative representations: compare the initialized frame once.
    static_assert(sizeof(Frame)==12&&std::has_unique_object_representations<Frame>::value,"exact frame bytes required");
    return std::memcmp(&a,&b,sizeof(Frame))==0;
#else
    return a.db[0]==b.db[0]&&a.db[1]==b.db[1]&&a.rails==b.rails&&a.peaks==b.peaks&&
        a.count[0]==b.count[0]&&a.count[1]==b.count[1]&&a.available==b.available&&a.guard==b.guard;
#endif
}
// 0 unavailable; 1 dim; 2 lit; 3 retained peak; 4 operator GUARD marker.
#if defined(NEPTUN_RF_CAL_ROLE)
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline unsigned pixel(const Frame& f,unsigned j,unsigned k){
#if defined(NEPTUN_RF_CAL_ROLE)
    if(!j&&f.guard&&f.guard<=60&&k+1==f.guard)return 4;
#else
    if(f.guard&&f.guard<=60&&k+1==f.guard)return 4;
#endif
    const unsigned peak=(f.peaks>>(8*j))&255u;
    if(peak<=60&&k<peak&&peak-k<=2)return 3;
    return f.available?(k<f.count[j]?2:1):0;
}
#endif
#if !defined(NEPTUN_RF_CAL_ROLE)
// Pack the two row-local quantities and invariant overlay state once.
// Host oracle still exposes the original Frame/pixel interface.
struct Span {unsigned first,last;};
inline uint32_t row_word(const Frame& f,unsigned j){
    const uint32_t p=uint8_t(f.peaks>>(8*j));
    return f.count[j]|(p<<8)|(uint32_t(f.available)<<16)|(uint32_t(f.guard)<<24);
}
inline Span changed_span(uint32_t next,uint32_t prev,bool full){
    if(full||((next^prev)>>8))return {0,60};
    const unsigned a=uint8_t(next),b=uint8_t(prev);
    return a<b?Span{a,b}:Span{b,a};
}
inline Span changed_span(const Frame& next,const Frame& prev,unsigned j,bool full){
    return changed_span(row_word(next,j),row_word(prev,j),full);
}
inline unsigned pixel_word(uint32_t row,unsigned k){
    const unsigned guard=row>>24,peak=(row>>8)&255u;
    if(guard&&guard<=60&&k+1==guard)return 4;
    if(peak<=60&&k<peak&&peak-k<=2)return 3;
    return (row&0x10000u)?(k<uint8_t(row)?2:1):0;
}
inline unsigned pixel(const Frame& f,unsigned j,unsigned k){return pixel_word(row_word(f,j),k);}
#endif
inline bool text_changed(const Frame& a,const Frame& b,unsigned j){
    return a.rails!=b.rails||a.available!=b.available||a.db[j]!=b.db[j];
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline void text(const Frame& f,unsigned j,char (&out)[8]){
    local_format::decimal(f.available?f.db[j]:presentation::unavailable,out);
    if(f.rails){
        if(!j){out[0]='O';out[1]='V';out[2]='L';out[3]=0;}
        else{
            unsigned n=f.rails;
            for(unsigned i=4;i;){out[--i]=char('0'+n%10);n/=10;}
            out[4]=0;
        }
    }
    // Opaque glyph backgrounds overwrite previous longer text. Never erase
    // the number field before writing it. Keep exactly seven glyph cells.
    bool end=false;
    for(unsigned i=0;i<7;++i){end=end||!out[i];if(end)out[i]=' ';}
    out[7]=0;
}
}
