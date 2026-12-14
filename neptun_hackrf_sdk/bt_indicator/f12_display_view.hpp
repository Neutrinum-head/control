// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "f12_display_timing.hpp"
// Presentation of existing private measurement data; no RX, DSP or IPC changes.
namespace neptun::f12::display {
constexpr unsigned columns=29, plot_height=32;
inline bool trace_valid(const Snapshot* s){
    if(!s||!s->context.valid()||!s->count||s->count>max_block||
       s->bins!=(s->count<scope_bins?s->count:scope_bins))return false;
    for(unsigned k=0;k<s->bins;++k)
        if(s->trace[k].lo>s->trace[k].hi||s->trace[k].hi>max_envelope)return false;
    return true;
}
struct ScopeView {
    uint8_t lo[scope_bins]{},hi[scope_bins]{};
    unsigned bins=0;
    // Fixed full-scale mapping; no separate normalization or IQ pass.
    static uint8_t pixel(uint16_t a){return uint8_t((uint32_t(a)*(plot_height-1)+max_envelope/2u)/max_envelope);}
    bool update(const Snapshot* s){
        if(!trace_valid(s)){const bool changed=bins!=0;bins=0;return changed;}
        bool changed=bins!=s->bins;
        for(unsigned k=0;k<s->bins;++k){
            const auto a=pixel(s->trace[k].lo),b=pixel(s->trace[k].hi);
            changed|=a!=lo[k]||b!=hi[k];lo[k]=a;hi[k]=b;
        }
        bins=s->bins;return changed;
    }
};
// 9-character cells (8-character value + space). Auto units and a decimal
// for small values. Never printf/FP; values not available remain a dash.
inline void cell(char* dst,bool available,uint64_t value,bool rate){
    for(unsigned k=0;k<9;++k)dst[k]=' ';
    if(!available){dst[0]='-';return;}
    const char* unit=rate?"mHz":"ns";
    uint64_t scale=1;
    if(value>=1000u){scale=1000u;unit=rate?"Hz":"us";}
    if(value>=1000000u){scale=1000000u;unit=rate?"kHz":"ms";}
    if(value>=1000000000u){scale=1000000000u;unit=rate?"MHz":"s";}
    // Valid timing() inputs are bounded to <2^40 ns / <=4e9 mHz.
    uint64_t whole=value/scale;
    unsigned digit=0;
    bool decimal=scale>1u&&whole<100u;
    if(decimal){digit=unsigned(((value%scale)*10u+scale/2u)/scale);if(digit==10u){++whole;digit=0;}}
    else if(scale>1u&&(value%scale)>=scale/2u)++whole;
    if(whole>=10000u){dst[0]='-';return;}
    char reverse[4];unsigned n=0;do{reverse[n++]=char('0'+whole%10u);whole/=10u;}while(whole);
    unsigned at=0;while(n)dst[at++]=reverse[--n];
    if(decimal){dst[at++]='.';dst[at++]=char('0'+digit);}
    dst[at++]=' ';while(*unit&&at<9u)dst[at++]=*unit++;
}
inline void timing_line(const Snapshot* s,char (&line)[columns+1]){
    const auto t=timing(trace_valid(s)?s:nullptr);
    for(unsigned k=0;k<columns;++k)line[k]=' ';
    cell(line,t.width_available,t.width_ns,false);
    cell(line+10,t.repetition_available,t.period_ns,false);
    cell(line+20,t.repetition_available,t.rate_millihz,true);
    line[columns]=0;
}
} // namespace neptun::f12::display
