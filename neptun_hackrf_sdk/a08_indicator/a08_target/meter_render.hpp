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

#if !defined(NEPTUN_RF_CAL_ROLE)
// Exact display-frame construction; no acquisition or measurement state is changed.
inline Frame display_frame(const presentation::Row& r,bool fresh_quality,uint16_t rails,uint32_t peaks,uint8_t guard){
    Frame f{{presentation::unavailable,presentation::unavailable},rails,uint16_t(peaks),{0,0},false,guard};
    if(fresh_quality&&(r.flags&presentation::Fresh)&&!rails){
        const unsigned a=(r.flags&presentation::PrimaryBar)?r.primary_count:0u;
        unsigned b=(r.flags&presentation::SecondaryBar)?r.secondary_count:0u;
        if(b<=60&&(peaks&0x01000000u)&&(r.flags&presentation::SecondaryBar))b=(peaks>>16)&255u;
        if(a<=60&&b<=60){
            f.available=true;f.count[0]=uint8_t(a);f.count[1]=uint8_t(b);
            f.db[0]=r.primary;f.db[1]=r.secondary;
        }
    }
    return f;
}
#endif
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
inline Span peak_span(uint32_t next,uint32_t prev,bool full){
    const uint32_t diff=next^prev;
    if(full||(diff>>16))return {0,60};
    const unsigned a=uint8_t(next),b=uint8_t(prev);
    const unsigned lo=a<b?a:b,hi=a<b?b:a;
    if(!(diff&0xff00u))return {lo,hi};
    const unsigned p=uint8_t(next>>8),q=uint8_t(prev>>8);
    const unsigned low=p<q?p:q,high=p<q?q:p;
    if(high>60||hi>60)return {0,60};
    const unsigned first=low<2?0:low-2;
    // Identical static overlays: old/new fill interval and decorative peak
    // intervals cover every possibly changed cell. Keep ascending draw order.
    if(lo==hi)return {first,high};
    return {lo<first?lo:first,hi>high?hi:high};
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
#if !defined(NEPTUN_RF_CAL_ROLE)
// A display key only. Finite inputs map to [-3277,3277], disjoint from
// all four reserved codes. Widen before negating and collapse -0 to 0.
inline int32_t integer_label(int16_t n){
    if(!presentation::finite(n))return n;
    const int32_t whole=local_format::div10_u16(uint32_t(n<0?-n:n)+5u);
    return n<0?-whole:whole;
}
// Only the aligned integer display uses this path. A null previous frame
// forces both rows (including parent invalidation and R transitions).
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool paint_label(const Frame& f,const Frame* old,unsigned j,char (&out)[8]){
    const int16_t db=f.available?f.db[j]:presentation::unavailable;
    if(old&&f.rails==old->rails&&f.available==old->available&&
       (db==old->db[j]||integer_label(db)==integer_label(old->db[j])))return false;
    std::memset(out,' ',7);
    out[7]=0;
    if(f.guard==255)out[0]='R';
    unsigned n=f.rails;
    bool negative=false;
    if(n){
        if(!j){out[4]='O';out[5]='V';out[6]='L';return true;}
    }else{
        const int32_t v=integer_label(db);
        if(!presentation::finite(db)){
            const unsigned i=db==presentation::above_range?3u:unsigned(db-presentation::unavailable);
            const unsigned len=i==2?3:4;
            std::memcpy(out+7-len,local_format::decimal_tokens[i],len);
            return true;
        }
        negative=v<0;
        n=unsigned(negative?-v:v);
    }
    unsigned pos=7;
    do{
        const unsigned q=local_format::div10_u16(n);
        out[--pos]=char('0'+n-q*10u);
        n=q;
    }while(f.rails?pos>3:n!=0);
    if(negative)out[pos-1]='-';
    return true;
}
template<bool Align=false,bool Integer=false>
#endif
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline void text(const Frame& f,unsigned j,char (&out)[8]){
#if defined(NEPTUN_RF_CAL_ROLE)
    local_format::decimal(f.available?f.db[j]:presentation::unavailable,out);
#endif
    if(f.rails){
        if(!j){out[0]='O';out[1]='V';out[2]='L';out[3]=0;}
        else{
            unsigned n=f.rails;
            for(unsigned i=4;i;){
#if defined(NEPTUN_RF_CAL_ROLE)
                out[--i]=char('0'+n%10);n/=10;
#else
                const auto q=local_format::div10_u16(n);
                out[--i]=char('0'+n-q*10u);n=q;
#endif
            }
            out[4]=0;
        }
    }
#if !defined(NEPTUN_RF_CAL_ROLE)
    else {
        const auto db=f.available?f.db[j]:presentation::unavailable;
        if(Integer&&presentation::finite(db)){
            const int32_t n=db;
            const uint32_t whole=local_format::div10_u16(uint32_t(n<0?-n:n)+5u);
            char* end=out;
            if(n<0&&whole)*end++='-';
            *profiles::append_u32(end,whole)=0;
        }else local_format::decimal(db,out);
    }
#endif
    // Opaque glyph backgrounds overwrite previous longer text. Never erase
    // the number field before writing it. Keep exactly seven glyph cells.
#if !defined(NEPTUN_RF_CAL_ROLE)
    if constexpr(Align){
        const unsigned n=unsigned(std::strlen(out));
        const unsigned pad=7-n;
        std::memmove(out+pad,out,n);
        std::memset(out,' ',pad);
    }else
#endif
    {
        bool end=false;
        for(unsigned i=0;i<7;++i){end=end||!out[i];if(end)out[i]=' ';}
    }
#if !defined(NEPTUN_RF_CAL_ROLE)
    if constexpr(Integer){if(f.guard==255)out[0]='R';}
#endif
    out[7]=0;
}
}
