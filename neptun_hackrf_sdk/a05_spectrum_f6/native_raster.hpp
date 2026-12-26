// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "native_consumers.hpp"
namespace neptun_khz {
struct ColumnRun {uint8_t lo,hi;void reset(){lo=255;hi=0;}void add(unsigned a,unsigned b){if(a<lo)lo=uint8_t(a);if(b>hi)hi=uint8_t(b);}bool contains(unsigned y)const{return y>=lo&&y<=hi;}bool same(const ColumnRun& r)const{return lo==r.lo&&hi==r.hi;}};
inline unsigned plot_y(unsigned level,unsigned depth,unsigned h){const unsigned db=80u-level;return (db>depth?depth:db)*(h-1u)/depth;}
// Qualified integer DDA from F17.6, no additional frequency arithmetic.
inline void raster_segment(ColumnRun* runs,unsigned x0,unsigned y0,unsigned x1,unsigned y1){
    if(x1<x0)return;
    if(x1==x0){runs[x0].add(y0<y1?y0:y1,y0<y1?y1:y0);return;}
    const unsigned dx=x1-x0,dy=y1>=y0?y1-y0:y0-y1,q=dy/dx,rem=dy-q*dx;
    unsigned error=0,y=y0;runs[x0].add(y,y);
    while(x0!=x1){++x0;error+=rem;unsigned move=q;if(error>=dx){error-=dx;++move;}const unsigned previous=y;y=y1>=y0?y+move:y-move;runs[x0].add(y<previous?y:previous,y<previous?previous:y);}
}
using ReadColumn=bool(*)(const void*,unsigned,Column&);
inline bool dense_span(const Grid& g,uint32_t lo,uint32_t hi){return hi>lo&&hi-lo>=((g.step*columns+2047u)>>11u);}
inline void raster_read(const Grid& g,const void* source,ReadColumn read,ColumnRun* runs,unsigned depth,unsigned h,bool dense){
    for(unsigned i=0;i<columns;++i)runs[i].reset();
    if(!source||!read||!depth||!h||h>208)return;
    Column prev{},cur{};unsigned px=0,py=0;bool have=false;
    for(unsigned x=0;x<columns;++x){if(!read(source,x,cur)||!cur.valid||!cur.generation||cur.level>80)continue;
        const unsigned y=plot_y(cur.level,depth,h);
        if(have&&connect_columns(g,prev,px,cur,x,dense,true))raster_segment(runs,px,py,x,y);else runs[x].add(y,y);
        prev=cur;px=x;py=y;have=true;
    }
}
inline bool read_live_column(const void* source,unsigned x,Column& out){out=static_cast<const Column*>(source)[x];return out.valid;}
inline bool read_saved_column(const void* source,unsigned x,Column& out){const auto& saved=*static_cast<const SavedTrace*>(source);if(saved.level[x]==255)return false;out={saved.key[x],1,saved.level[x],true};return true;}
inline void raster_columns(const Grid& g,const Column* data,ColumnRun* runs,unsigned depth,unsigned h,uint32_t lo,uint32_t hi){raster_read(g,data,read_live_column,runs,depth,h,dense_span(g,lo,hi));}
inline void saved_runs(const SavedTrace& saved,ColumnRun* runs,unsigned depth,unsigned h){raster_read(saved.grid,&saved,read_saved_column,runs,depth,h,dense_span(saved.grid,saved.view_lo,saved.view_hi));}
}
