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
// Fixed raw dBFS display only. No new signal estimate: the number is
// exactly the already accepted DB10 code. Upper bar spans -120..0 dBFS.
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline void raw_frame(Frame& f,int16_t db10){
    f.available=presentation::finite(db10);
    f.db[0]=f.available?db10:presentation::unavailable;
    f.db[1]=presentation::unavailable;
    f.count[0]=!f.available||db10<=-1200?0:db10>=0?60:uint8_t((int(db10)+1200)/20);
    f.count[1]=0;f.rails=0;f.peaks=0;
}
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
