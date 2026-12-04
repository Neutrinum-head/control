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
