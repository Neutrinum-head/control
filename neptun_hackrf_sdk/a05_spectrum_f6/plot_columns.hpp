// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#ifndef F10E_MATH_ATTR

#if defined(NEPTUN_F10E_IPA_MATH)
#define F10E_MATH_ATTR __attribute__((noinline,noclone))
#else
#define F10E_MATH_ATTR __attribute__((noipa))
#endif
#endif
namespace neptun_a05 {
constexpr unsigned plot_width=205,plot_max_height=208;
constexpr uint8_t no_row=255;
// RX faults replace AP/SWT, never allocate extra plot rows. CSV/CAL layouts
// are deliberately unchanged; explicit marker delta rows remain independent.
inline bool rx_fault_message(const char* status){return status[0]=='R'&&status[1]=='X'&&status[2]==' ';}
// Status replaces header content, never changes the graph rectangle.
inline unsigned plot_message_rows(const char*,const char*){return 0u;}
// Exact text cache update: compare only initialized cache bytes on a
// full redraw, and use the cache itself as the padded output buffer.
F10E_MATH_ATTR inline bool cache_line(char* cache,unsigned n,const char* data,unsigned len,bool changed){
    for(unsigned i=0;i<n;++i){
        const char c=i<len?data[i]:' ';
        if(!changed&&cache[i]!=c)changed=true;
        cache[i]=c;
    }
    return changed;
}
struct ColumnRun {
    uint8_t lo,hi;
    void reset(){lo=no_row;hi=0;}
    void add(unsigned a,unsigned b){
        if(a<lo)lo=uint8_t(a);
        if(b>hi)hi=uint8_t(b);
    }
    bool contains(unsigned y)const{return y>=lo&&y<=hi;}
    bool same(const ColumnRun& r)const{return lo==r.lo&&hi==r.hi;}
};
// Return the smallest contiguous dirty span covering all changed layers.
#if defined(NEPTUN_F10F_DIRTY_OUTLINE)
__attribute__((noipa))
#endif
inline ColumnRun dirty_rows(const ColumnRun& old,const ColumnRun& next,unsigned h,bool full,
                            unsigned old_v,unsigned new_v,unsigned old_h,unsigned new_h,unsigned old_tick,unsigned new_tick){
    ColumnRun d;d.reset();
    if(full||old_v!=new_v)return {0,uint8_t(h-1)};
    if(!old.same(next)){
        if(old.lo!=no_row)d.add(old.lo,old.hi);
        if(next.lo!=no_row)d.add(next.lo,next.hi);
    }
    if(old_h!=new_h){
        if(old_h<h)d.add(old_h,old_h);
        if(new_h<h)d.add(new_h,new_h);
    }
    if(old_tick!=new_tick){
        if(old_tick<h)d.add(old_tick,old_tick+5<h?old_tick+5:h-1);
        if(new_tick<h)d.add(new_tick,new_tick+5<h?new_tick+5:h-1);
    }
    return d;
}
// Map a visible request to a cursor column without 64-bit division.
F10E_MATH_ATTR inline unsigned marker_column(int64_t lo,int64_t hi,int64_t hz){
    if(hz<lo||hz>=hi||hi<=lo)return no_row;
    const uint64_t scaled=uint64_t(hz-lo)*plot_width,span=uint64_t(hi-lo);
    unsigned a=0,b=plot_width;
    while(a+1<b){const unsigned m=(a+b)/2;if(scaled>=span*m)a=m;else b=m;}
    return a;
}
using ReadColumn=bool(*)(const void*,unsigned,neptun_module::Column&);
F10E_MATH_ATTR inline bool read_live_column(const void* source,unsigned x,neptun_module::Column& out){
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
    return static_cast<const neptun_module::Trace*>(source)->read_column(x,out);
#else
    out=static_cast<const neptun_module::Column*>(source)[x];return out.valid;
#endif
}
// Read a measured column, or a nearby genuine sparse bin within half a bin.
// Never invent a level at an uncovered cursor.
F10E_MATH_ATTR inline bool marker_sample_read(const void* source,ReadColumn read,unsigned cursor,
                          neptun_module::Frequency requested,neptun_module::Frequency step,
                          neptun_module::Peak& out){
    if(cursor>=plot_width||!source)return false;
    neptun_module::Column c{};
    if(read(source,cursor,c)&&c.valid&&c.generation){out.sample=c;out.column=cursor;return true;}
    if(requested<0)return false;
    bool found=false;uint64_t distance=0;
    for(unsigned x=0;x<plot_width;++x){
        if(!read(source,x,c)||!c.valid||!c.generation||c.frequency<0)continue;
        const uint64_t d=uint64_t(c.frequency>=requested?c.frequency-requested:requested-c.frequency);
        if(!found||d<distance||(d==distance&&c.frequency<out.sample.frequency)){
            out.sample=c;out.column=x;distance=d;found=true;
        }
    }
    return found&&step>=0&&distance<=uint64_t(step/2);
}
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
inline bool marker_sample(const neptun_module::Trace* cols,unsigned cursor,
#else
inline bool marker_sample(const neptun_module::Column* cols,unsigned cursor,
#endif
                          neptun_module::Frequency requested,neptun_module::Frequency step,
                          neptun_module::Peak& out){
    return marker_sample_read(cols,read_live_column,cursor,requested,step,out);
}
// Overlay priority: cursors remain visible even where they cross the trace.
// IDs 3/4/5 map to yellow/magenta/green.
inline unsigned overlay_layer(const ColumnRun& r,unsigned row,unsigned vertical,unsigned horizontal,unsigned peak){
    if(vertical)return vertical==2?4u:3u;
    if(row==horizontal)return 5;
    if(peak!=no_row&&row>=peak&&row<peak+6)return 3;
    return r.contains(row)?2u:0u;
}
inline unsigned plot_y(unsigned level,unsigned depth,unsigned h){
    const unsigned db=80u-level;
    return (db>depth?depth:db)*(h-1)/depth;
}
// One integer raster path for live and restored traces. Readers are explicit
// function pointers so the loop and line rasterizer are emitted only once.
// Exact bounded DDA for the 205 x <=208 pixel viewport. Divide once,
// then accumulate remainder, preserving inclusive raster spans.
F10E_MATH_ATTR inline void raster_segment(ColumnRun* runs,unsigned x0,unsigned y0,unsigned x1,unsigned y1){
    if(x1<x0)return;
    if(x1==x0){runs[x0].add(y0<y1?y0:y1,y0<y1?y1:y0);return;}
    const unsigned dx=x1-x0,dy=y1>=y0?y1-y0:y0-y1;
    const unsigned q=dy/dx,rem=dy-q*dx;
    unsigned error=0,y=y0;
    runs[x0].add(y,y);
    while(x0!=x1){
        ++x0;error+=rem;
        unsigned move=q;
        if(error>=dx){error-=dx;++move;}
        const unsigned previous=y;
        y=y1>=y0?y+move:y-move;
        runs[x0].add(y<previous?y:previous,y<previous?previous:y);
    }
}
F10E_MATH_ATTR inline void raster_read(const void* source,ReadColumn read,ColumnRun* runs,unsigned depth,unsigned h,
                            neptun_module::Frequency step,bool dense){
    for(unsigned i=0;i<plot_width;++i)runs[i].reset();
    neptun_module::Column prev{},cur{};
    unsigned prev_x=0;bool have=false;
    for(unsigned x=0;x<plot_width;++x){
        if(!read(source,x,cur)||!cur.valid||!cur.generation)continue;
        const unsigned y=plot_y(cur.level,depth,h);
        if(have&&neptun_core::connect_columns(prev,prev_x,cur,x,step,dense,true)){
            raster_segment(runs,prev_x,plot_y(prev.level,depth,h),x,y);
        }else runs[x].add(y,y);
        prev=cur;prev_x=x;have=true;
    }
}
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
inline void raster_columns(const neptun_module::Trace* columns,ColumnRun* runs,unsigned depth,unsigned h,
#else
inline void raster_columns(const neptun_module::Column* columns,ColumnRun* runs,unsigned depth,unsigned h,
#endif
                           neptun_module::Frequency step,bool dense){
    raster_read(columns,read_live_column,runs,depth,h,step,dense);
}

// Palette IDs: background, grid, reference, live, peak/AP, H1, M2, M1, H2.
// The old per-pixel precedence is preserved exactly, including crossings.
enum PlotInk:unsigned { Background,GridInk,ReferenceInk,LiveInk,PeakInk,H1Ink,M2Ink,M1Ink,H2Ink };
template<class Pixel>
__attribute__((noipa)) void fill_span(Pixel* out,const Pixel& value,unsigned lo,unsigned hi,const ColumnRun& dirty){
    if(lo<dirty.lo)lo=dirty.lo;
    if(hi>dirty.hi)hi=dirty.hi;
    for(unsigned y=lo;y<=hi;++y)out[y]=value;
}
template<class Pixel>
__attribute__((noipa)) void paint_column(Pixel* out,const Pixel* ink,const ColumnRun& dirty,
    const ColumnRun& live,const ColumnRun* ref,unsigned h,bool vgrid,unsigned vertical,
    unsigned horizontal,unsigned horizontal2,unsigned tick,bool archived=false,bool reference_top=false){
    if(dirty.lo==no_row||dirty.hi>=h)return;
    if(vertical){fill_span(out,ink[vertical==3?PeakInk:vertical==1?M1Ink:M2Ink],dirty.lo,dirty.hi,dirty);return;}
    fill_span(out,ink[vgrid?GridInk:Background],dirty.lo,dirty.hi,dirty);
    if(!vgrid)for(unsigned q=1;q<4;++q){
        const unsigned y=q*(h-1)/4u;fill_span(out,ink[GridInk],y,y,dirty);
    }
    if(!reference_top&&ref&&ref->lo!=no_row)fill_span(out,ink[ReferenceInk],ref->lo,ref->hi,dirty);
    if(live.lo!=no_row)fill_span(out,ink[archived?ReferenceInk:LiveInk],live.lo,live.hi,dirty);
    if(reference_top&&ref&&ref->lo!=no_row)fill_span(out,ink[ReferenceInk],ref->lo,ref->hi,dirty);
    if(tick!=no_row)fill_span(out,ink[PeakInk],tick,tick+5,dirty);
    if(horizontal2<h)fill_span(out,ink[H2Ink],horizontal2,horizontal2,dirty);
    if(horizontal<h)fill_span(out,ink[H1Ink],horizontal,horizontal,dirty);
}
// Precedence exactly matches F4 painter: grid, full markers/horizontal,
// trace, peak tick. Outer border is rendered separately on layout change.
inline unsigned pixel_layer(const ColumnRun& r,unsigned x,unsigned y,unsigned h,
                            bool vertical,unsigned horizontal,unsigned peak){
    if(peak!=no_row&&y>=peak&&y<peak+6)return 3;
    if(r.contains(y))return 2;
    if(vertical||y==horizontal)return 3;
    if(x==51||x==102||x==153||y==(h-1)/4||y==2*(h-1)/4||y==3*(h-1)/4)return 1;
    return 0;
}
}
