// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_a05 {
constexpr unsigned plot_width=205,plot_max_height=208;
constexpr uint8_t no_row=255;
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
inline ColumnRun dirty_rows(const ColumnRun& old,const ColumnRun& next,unsigned h,bool full,
                            unsigned old_v,unsigned new_v,unsigned old_h,unsigned new_h,unsigned old_tick,unsigned new_tick){
    ColumnRun d;d.reset();
    if(full||old_v!=new_v){d.add(0,h-1);return d;}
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
inline unsigned marker_column(int64_t lo,int64_t hi,int64_t hz){
    if(hz<lo||hz>=hi||hi<=lo)return no_row;
    const uint64_t scaled=uint64_t(hz-lo)*plot_width,span=uint64_t(hi-lo);
    unsigned a=0,b=plot_width;
    while(a+1<b){const unsigned m=(a+b)/2;if(scaled>=span*m)a=m;else b=m;}
    return a;
}
// Read a measured column, or a nearby genuine sparse bin within half a bin.
// Never invent a level at an uncovered cursor.
inline bool marker_sample(const neptun_module::Column* cols,unsigned cursor,
                          neptun_module::Frequency requested,neptun_module::Frequency step,
                          neptun_module::Peak& out){
    if(cursor>=plot_width)return false;
    if(cols[cursor].valid&&cols[cursor].generation){out.sample=cols[cursor];out.column=cursor;return true;}
    if(!neptun_core::nearest_marker(cols,plot_width,requested,out))return false;
    const auto d=out.sample.frequency-requested;
    return d>=-step/2&&d<=step/2;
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
inline void raster_columns(const neptun_module::Column* columns,ColumnRun* runs,unsigned depth,unsigned h,
                           neptun_module::Frequency step,bool dense){
    for(unsigned i=0;i<plot_width;++i)runs[i].reset();
    const auto draw=[&](unsigned x,unsigned lo,unsigned hi){runs[x].add(lo,hi);};
    neptun_core::visit_trace(columns,plot_width,step,dense,
        [&](size_t x,uint8_t v){const auto y=plot_y(v,depth,h);draw(unsigned(x),y,y);},
        [&](size_t a,uint8_t av,size_t b,uint8_t bv){
            neptun_core::raster_line(unsigned(a),plot_y(av,depth,h),unsigned(b),plot_y(bv,depth,h),draw);
        },[](neptun_module::Frequency,neptun_module::Frequency){return true;});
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
