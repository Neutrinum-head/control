// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <iostream>
#include "../neptun_core/trace_tools.hpp"
#include "plot_columns.hpp"
int main(){
 using namespace neptun_a05;
 neptun_module::Column c[plot_width]{};
 ColumnRun old[plot_width],now[plot_width];
 uint32_t seed=123;
 auto rnd=[&](){seed=1664525u*seed+1013904223u;return seed>>16;};
 for(unsigned pass=0;pass<1000;++pass){
  const unsigned h=16+rnd()%193,depth=40+20*(rnd()%3);
  const bool dense=bool(rnd()%2);
  for(unsigned x=0;x<plot_width;++x){
    c[x].valid=bool(rnd()%4);c[x].generation=1+rnd()%2;
    c[x].frequency=1000000+int64_t(x)*1000;c[x].level=uint8_t(rnd()%81);
    old[x].reset();
  }
  const auto draw=[&](unsigned x,unsigned lo,unsigned hi){old[x].add(lo,hi);};
  neptun_core::visit_trace(c,plot_width,1000,dense,
    [&](size_t x,uint8_t v){const auto y=plot_y(v,depth,h);draw(unsigned(x),y,y);},
    [&](size_t a,uint8_t av,size_t b,uint8_t bv){neptun_core::raster_line(unsigned(a),plot_y(av,depth,h),unsigned(b),plot_y(bv,depth,h),draw);},
    [](neptun_module::Frequency,neptun_module::Frequency){return true;});
  raster_columns(c,now,depth,h,1000,dense);
  for(unsigned x=0;x<plot_width;++x)assert(old[x].same(now[x]));
 }
 for(unsigned dx=1;dx<plot_width;++dx)for(unsigned dy=0;dy<plot_max_height;++dy)for(bool falling:{false,true}){
    const unsigned y0=falling?dy:0,y1=falling?0:dy;
    for(unsigned x=0;x<=dx;++x){old[x].reset();now[x].reset();}
    neptun_core::raster_line(0,y0,dx,y1,[&](unsigned x,unsigned lo,unsigned hi){old[x].add(lo,hi);});
    raster_segment(now,0,y0,dx,y1);
    for(unsigned x=0;x<=dx;++x)assert(old[x].same(now[x]));
 }
 std::cout<<"F10A BOUNDED DDA EXHAUSTIVE DIFFERENTIAL PASS\n";
 std::cout<<"F6 SHARED RASTER DIFFERENTIAL HOST PASS\n";
}
