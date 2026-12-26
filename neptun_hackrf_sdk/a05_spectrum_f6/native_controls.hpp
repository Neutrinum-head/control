// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "native_records.hpp"
namespace neptun_khz {
// Keypad magnitude: 2000 units/MHz, or 2000 units per integer dB.
// Half-kHz center survives odd-width spans without using absolute Hz.
// Other frequencies require integral kHz. No legacy Hz keypad adapters.
constexpr unsigned keypad_scale=2000u;
inline int32_t parse_native_number(const char* s,unsigned n){
    if(!s||!n||n>9)return -1;
    uint32_t whole=0,frac=0;unsigned nw=0,nf=0;bool dot=false;
    for(unsigned i=0;i<n;++i){const char c=s[i];if(c=='.'){if(dot)return -1;dot=true;continue;}if(c<'0'||c>'9')return -1;
        const unsigned v=unsigned(c-'0');if(dot){if(++nf>4)return -1;frac=frac*10u+v;}else{if(++nw>4)return -1;whole=whole*10u+v;}}
    if(!nw&&!nf)return -1;
    while(nf++<4)frac*=10u;
    if(frac%5u)return -1;
    return int32_t(whole*keypad_scale+frac/5u);
}
inline unsigned format_native_number(int32_t value,char* out,bool cursor=false){
    const unsigned scale=cursor?10000u:keypad_scale;
    if(!out||value<0||uint32_t(value)>=10000u*scale)return 0;
    const uint32_t v=uint32_t(value),whole=v/scale,rem=v-whole*scale;
    char d[4];uint32_t m=whole;unsigned n=0;do{const unsigned q=m/10u;d[n++]=char('0'+m-q*10u);m=q;}while(m);
    unsigned p=0;while(n)out[p++]=d[--n];
    if(rem){out[p++]='.';uint32_t f=cursor?rem:rem*5u;char frac[4];for(unsigned i=4;i;){const unsigned q=f/10u;frac[--i]=char('0'+f-q*10u);f=q;}
        unsigned end=4;while(end&&frac[end-1]=='0')--end;for(unsigned i=0;i<end;++i)out[p++]=frac[i];}
    return p;
}
enum class NumberResult {Ok,Grid,Invalid};
inline bool marker_in_range(const Channel& c,uint32_t khz){return khz>=c.start_khz&&khz<c.stop_khz;}
inline void keep_markers_visible(const Channel& c,Markers& m){
    if(c.stop_khz<=c.start_khz)return;
    const uint32_t w=c.stop_khz-c.start_khz;
    if(!marker_in_range(c,m.a_khz))m.a_khz=c.start_khz+w/3u;
    if(!marker_in_range(c,m.b_khz))m.b_khz=c.start_khz+(w*2u)/3u;
    if(m.level< -int(c.depth))m.level=-int(c.depth);
    if(m.level2< -int(c.depth))m.level2=-int(c.depth);
}
inline NumberResult apply_number(Channel& c,uint32_t& ref,Markers& m,unsigned field,int32_t value){
    if(value<0||uint32_t(value)>max_khz*2u)return NumberResult::Invalid;
    const uint32_t v=uint32_t(value);
    if(field==0||field==1||field==12||field==17||field==18){if(v&1u)return NumberResult::Grid;
        const uint32_t khz=v/2u;
        if(field==0)c.start_khz=khz;else if(field==1)c.stop_khz=khz;else if(field==12)ref=khz;else if(field==17)m.a_khz=khz;else m.b_khz=khz;return NumberResult::Ok;}
    if((field!=8&&field!=15)||c.stop_khz<=c.start_khz||c.stop_khz>max_khz)return NumberResult::Invalid;
    if(field==15&&(!v||(v&1u)))return !v?NumberResult::Invalid:NumberResult::Grid;
    const uint32_t middle=field==8?v:c.start_khz+c.stop_khz,half=field==8?c.stop_khz-c.start_khz:v/2u;
    if(middle<half||middle+half>2u*max_khz)return NumberResult::Invalid;
    if((middle-half)&1u)return NumberResult::Grid;
    c.start_khz=(middle-half)/2u;c.stop_khz=(middle+half)/2u;return NumberResult::Ok;
}
// Cursor X is held across viewport edits; STEP/keypad use exact kHz.
// Touch retains its sub-kHz display coordinate until another frequency edit.
inline unsigned screen_marker(const Channel& c,const Markers& m,unsigned slot){
    return m.screen[slot]<columns?m.screen[slot]:
           marker_column(c.start_khz,c.stop_khz,slot?m.b_khz:m.a_khz);
}
// Display frequency in 100-Hz units; this is a cursor coordinate, not
// a claim of RF measurement precision. Local product and total fit uint32.
inline uint32_t cursor_100hz(const Channel& c,const Markers& m,unsigned slot){
    const unsigned x=m.screen[slot];
    if(x>=columns)return 10u*(slot?m.b_khz:m.a_khz);
    const uint32_t p=(c.stop_khz-c.start_khz)*x,q=p/columns,r=p-q*columns;
    const uint32_t v=(c.start_khz+q)*10u+(r*10u+columns/2u)/columns;
    return v<c.stop_khz*10u?v:c.stop_khz*10u-1u;
}
inline uint32_t screen_khz(const Channel& c,unsigned x){
    // The column denotes its left frequency edge; keep the right edge exclusive.
    return c.start_khz+((c.stop_khz-c.start_khz)*x+columns/2u)/columns;
}
inline void set_screen_marker(const Channel& c,Markers& m,unsigned slot,unsigned x){
    if(x>=columns)x=columns-1;
    m.screen[slot]=uint8_t(x);
    const uint32_t k=screen_khz(c,x);
    (slot?m.b_khz:m.a_khz)=k<c.stop_khz?k:c.stop_khz-1;
}
inline void preserve_screen_markers(const Channel& old,const Channel& next,Markers& m){
    for(unsigned slot=0;slot<2;++slot){
        unsigned x=screen_marker(old,m,slot);
        if(x>=columns)x=(slot+1u)*columns/3u;
        set_screen_marker(next,m,slot,x);
    }
}
inline bool adjust_screen_marker(const Channel& c,Markers& m,unsigned slot,int d){
    unsigned x=screen_marker(c,m,slot);
    if(x>=columns)x=(slot+1u)*columns/3u;
    const int q=int(x)+d;
    const unsigned next=q<0?0u:q>=int(columns)?columns-1u:unsigned(q);
    set_screen_marker(c,m,slot,next);
    return x!=next;
}
inline int32_t quick_value(const Channel& c,const Markers& m,unsigned id){
    if(id==0)return int32_t(c.start_khz*2u);
    if(id==1)return int32_t(c.stop_khz*2u);
    if(id==8)return int32_t(c.start_khz+c.stop_khz);
    if(id==15)return int32_t((c.stop_khz-c.start_khz)*2u);
    if(id==9)return int32_t(c.step_khz*2u);
    if(id==17)return int32_t(m.a_khz*2u);
    if(id==18)return int32_t(m.b_khz*2u);
    const int magnitude=id==19||id==24?-int(id==19?m.level:m.level2):int(id==2?c.lna:id==3?c.vga:c.depth);
    return magnitude*int32_t(keypad_scale);
}
inline bool quick_db(unsigned id){return id==2||id==3||id==7;}
inline bool quick_field(unsigned id){return id<=3||id==7||id==8||id==9||id==15||id==17||id==18||id==19||id==24;}
template<bool Legacy=true> inline NumberResult apply_quick_number(Channel& c,Markers& m,unsigned id,int32_t value){
    if(!quick_field(id)||value<0)return NumberResult::Invalid;
    auto next=c;auto mark=m;const uint32_t v=uint32_t(value);
    if(id==19||id==24){if(v>uint32_t(c.depth)*keypad_scale||v%keypad_scale)return NumberResult::Invalid;(id==19?mark.level:mark.level2)=int8_t(-int(v/keypad_scale));}
    else if(quick_db(id)){if(v>80u*keypad_scale||v%keypad_scale)return NumberResult::Invalid;const auto x=uint8_t(v/keypad_scale);if(id==2)next.lna=x;else if(id==3)next.vga=x;else next.depth=x;}
    else if(id==9){if(v>2000000u)return NumberResult::Invalid;if(v&1u)return NumberResult::Grid;next.step_khz=v/2u;}
    else{
        if constexpr(Legacy){uint32_t ref=0;const auto result=apply_number(next,ref,mark,id,value);if(result!=NumberResult::Ok)return result;}
        else{
            if((id!=17&&id!=18)||v>max_khz*2u)return NumberResult::Invalid;
            if(v&1u)return NumberResult::Grid;
            (id==17?mark.a_khz:mark.b_khz)=v/2u;
        }
    }
    if(!neptun_config::valid_request(next)||(id==17&&!marker_in_range(next,mark.a_khz))||(id==18&&!marker_in_range(next,mark.b_khz)))return NumberResult::Invalid;
    keep_markers_visible(next,mark);c=next;m=mark;return NumberResult::Ok;
}
inline bool adjust_marker(const Channel& c,Markers& m,unsigned id,int delta){
    if((id!=17&&id!=18)||!neptun_config::valid_request(c)||!delta)return false;
    if(delta>32)delta=32;else if(delta< -32)delta=-32;
    auto& k=id==17?m.a_khz:m.b_khz;
    const int32_t v=int32_t(k)+delta*int32_t(c.step_khz),lo=int32_t(c.start_khz),hi=int32_t(c.stop_khz-1u);
    k=uint32_t(v<lo?lo:v>hi?hi:v);return true;
}
inline int32_t setup_value(const Channel& c,const Reference& r,const Markers& m,unsigned id){
    if(id==12)return int32_t(r.khz*2u);
    return int32_t(id==6?c.average:id==10?int(neptun_config::fft_size(c)):id==13?-int(r.input_dbm):-int(m.level))*int32_t(keypad_scale);
}
}
