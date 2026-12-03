// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <cstddef>
#include "../spectrum_module/spectrum_module.hpp"
namespace neptun_core {
using neptun_module::Column;
using neptun_module::Frequency;
using neptun_module::Peak;
// A gap between display columns is not necessarily a gap between measured
// bins. Dense adjacent columns may each contain a max-reduced group of bins.
// Sparse columns may be connected only for adjacent measured bins.
// No connecting generations, unknown samples, or unverified intervals.
inline bool connect_columns(const Column& a,size_t ax,const Column& b,size_t bx,
                            Frequency bin_step,bool dense,bool qualified_interval){
    if(!qualified_interval||!a.valid||!b.valid||!a.generation||
       a.generation!=b.generation||bx<=ax||bin_step<=0||
       a.frequency<0||b.frequency<=a.frequency)return false;
    if(dense&&bx-ax==1)return true;
    return b.frequency-a.frequency==bin_step;
}
// Renderer calls this only with accepted nominal-grid samples. A separate
// coverage predicate may reject a segment (e.g. an unqualified RF interval).
// Point callback preserves genuine samples; line callback draws display only.
template<class Point,class Line,class Coverage>
inline void visit_trace(const Column* columns,size_t width,Frequency bin_step,
                        bool dense,Point point,Line line,Coverage coverage){
    if(!columns||!width)return;
    size_t previous=0;bool have=false;
    for(size_t x=0;x<width;++x){
        const auto& c=columns[x];
        if(!c.valid||!c.generation)continue;
        if(have&&connect_columns(columns[previous],previous,c,x,bin_step,dense,
                                 coverage(columns[previous].frequency,c.frequency)))
            line(previous,columns[previous].level,x,c.level);
        else point(x,c.level);
        previous=x;have=true;
    }
}
// Integer display-only interpolation. Emits inclusive vertical pixel runs,
// using existing native draw_vline, with both endpoints included.
// Coordinates are bounded by caller's plot rectangle.
template<class Run>
inline bool raster_line(unsigned x0,unsigned y0,unsigned x1,unsigned y1,Run run){
    if(x1<x0)return false;
    if(x0==x1){
        const unsigned lo=y0<y1?y0:y1,hi=y0<y1?y1:y0;
        run(x0,lo,hi);return true;
    }
    const uint64_t dx=uint64_t(x1)-x0;
    const bool rising=y1>=y0;
    const uint64_t dy=rising?uint64_t(y1)-y0:uint64_t(y0)-y1;
    uint64_t error=0;unsigned y=y0;
    run(x0,y,y);
    for(unsigned x=x0;x!=x1;){
        ++x;error+=dy;
        const unsigned previous=y;
        const unsigned move=unsigned(error/dx);error%=dx;
        y=rising?y+move:y-move;
        run(x,y<previous?y:previous,y<previous?previous:y);
    }
    return true;
}
// Manual marker is a selected measured, displayed sample, not an
// interpolated pixel or a claim that every original FFT bin remains in RAM.
inline bool nearest_marker(const Column* columns,size_t width,Frequency requested,Peak& out){
    if(!columns||requested<0)return false;
    bool found=false;uint64_t distance=0;
    for(size_t i=0;i<width;++i){
        const auto& c=columns[i];
        if(!c.valid||!c.generation||c.frequency<0)continue;
        const uint64_t d=uint64_t(c.frequency>=requested?c.frequency-requested:requested-c.frequency);
        if(!found||d<distance||(d==distance&&c.frequency<out.sample.frequency)){
            out.sample=c;out.column=i;distance=d;found=true;
        }
    }
    return found;
}
struct Delta {
    Frequency frequency{};
    int level_db{};
    bool same_generation{};
};
inline bool delta_marker(const Peak& reference,const Peak& current,Delta& out){
    const auto& a=reference.sample;const auto& b=current.sample;
    if(!a.valid||!b.valid||!a.generation||!b.generation||
       a.frequency<0||b.frequency<0||a.level>80||b.level>80)return false;
    out.frequency=b.frequency-a.frequency;
    out.level_db=int(b.level)-int(a.level);
    out.same_generation=a.generation==b.generation;
    return true;
}
inline bool horizontal_delta(const Peak& marker,int reference_dbfs,int& delta_db){
    if(!marker.sample.valid||!marker.sample.generation||marker.sample.level>80||
       reference_dbfs< -80||reference_dbfs>0)return false;
    delta_db=int(marker.sample.level)-80-reference_dbfs;return true;
}
}
