// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "local_format.hpp"
namespace neptun_indicator::meter_render {
struct Frame {
    int16_t db[2];
    uint16_t rails,peaks;
    uint8_t count[2];
    bool available;
};
inline bool equal(const Frame& a,const Frame& b){
    return a.db[0]==b.db[0]&&a.db[1]==b.db[1]&&a.rails==b.rails&&a.peaks==b.peaks&&
        a.count[0]==b.count[0]&&a.count[1]==b.count[1]&&a.available==b.available;
}
// 0 unavailable; 1 dim; 2 lit; 3 retained peak.
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline unsigned pixel(const Frame& f,unsigned j,unsigned k){
    const unsigned peak=(f.peaks>>(8*j))&255u;
    if(peak<=60&&k<peak&&peak-k<=2)return 3;
    return f.available?(k<f.count[j]?2:1):0;
}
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
            for(unsigned i=4;i;){
                const uint32_t q=local_format::div10_u16(uint16_t(n));
                out[--i]=char('0'+n-q*10u);n=q;
            }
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
