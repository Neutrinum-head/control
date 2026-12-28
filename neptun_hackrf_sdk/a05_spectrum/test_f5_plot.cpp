// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdint>
#include <iostream>
#include "../neptun_core/trace_tools.hpp"
#include "plot_columns.hpp"
int main(){
    using namespace neptun_a05;
    neptun_module::Column cols[plot_width]{};
    ColumnRun runs[plot_width]{};
    constexpr unsigned h=177,depth=80;
    bool expected[plot_width][h]{};
    for(unsigned k=0;k<128;++k){
        for(auto& c:cols)c.valid=false;
        const unsigned a=k%31,b=a+1+k%7,c=b+2;
        cols[a].valid=true;cols[a].generation=1;cols[a].frequency=1000;cols[a].level=uint8_t(k%81);
        cols[b].valid=true;cols[b].generation=1;cols[b].frequency=2000;cols[b].level=uint8_t((k*11)%81);
        cols[c].valid=true;cols[c].generation=2;cols[c].frequency=3000;cols[c].level=30;
        for(auto& row:expected)for(auto& pixel:row)pixel=false;
        auto draw=[&](unsigned x,unsigned lo,unsigned hi){for(unsigned y=lo;y<=hi;++y)expected[x][y]=true;};
        neptun_core::visit_trace(cols,plot_width,1000,false,
            [&](size_t x,uint8_t v){const auto y=plot_y(v,depth,h);draw(unsigned(x),y,y);},
            [&](size_t x,uint8_t v,size_t z,uint8_t w){neptun_core::raster_line(unsigned(x),plot_y(v,depth,h),unsigned(z),plot_y(w,depth,h),draw);},
            [](neptun_module::Frequency,neptun_module::Frequency){return true;});
        raster_columns(cols,runs,depth,h,1000,false);
        for(unsigned x=0;x<plot_width;++x)for(unsigned y=0;y<h;++y)assert(runs[x].contains(y)==expected[x][y]);
        assert(runs[b+1].lo==no_row);
    }
    ColumnRun r;r.reset();r.add(10,20);
    assert(pixel_layer(r,1,15,h,true,no_row,no_row)==2);
    assert(pixel_layer(r,1,15,h,true,no_row,12)==3);
    assert(pixel_layer(r,51,5,h,false,no_row,no_row)==1);
    assert(pixel_layer(r,1,5,h,false,5,no_row)==3);
    assert(pixel_layer(r,1,5,h,false,no_row,no_row)==0);
    assert(r.same(r));ColumnRun blank;blank.reset();assert(!blank.same(r));
    std::cout<<"F5_INCREMENTAL_RASTER_HOST_PASS\n";
}
