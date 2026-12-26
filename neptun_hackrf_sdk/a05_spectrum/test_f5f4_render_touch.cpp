// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdint>
#include <iostream>
#include "../neptun_core/trace_tools.hpp"
#include "plot_columns.hpp"
#include "keypad_entry.hpp"
int main(){
    using namespace neptun_a05;
    uint32_t seed=0x17a0b5u;
    auto rnd=[&](){seed=seed*1664525u+1013904223u;return seed>>16;};
    uint64_t total=0,partial=0;
    for(unsigned k=0;k<30000;++k){
        const unsigned h=16+rnd()%193,x=rnd()%plot_width;
        ColumnRun a,b;a.reset();b.reset();
        auto run=[&](ColumnRun& r){if(rnd()%5){unsigned lo=rnd()%h,hi=lo+rnd()%(h-lo);r.add(lo,hi);}};
        run(a);run(b);
        const bool av=rnd()%9==0,bv=rnd()%9==0,full=k%29==0;
        const unsigned ah=rnd()%3==0?rnd()%h:no_row,bh=rnd()%3==0?rnd()%h:no_row;
        const unsigned at=rnd()%3==0?rnd()%h:no_row,bt=rnd()%3==0?rnd()%h:no_row;
        const auto d=dirty_rows(a,b,h,full,av,bv,ah,bh,at,bt);
        if(d.lo!=no_row){assert(d.lo<=d.hi&&d.hi<h);partial+=unsigned(d.hi)-d.lo+1;}
        total+=h;
        for(unsigned y=0;y<h;++y){
            const auto old=pixel_layer(a,x,y,h,av,ah,at);
            const auto next=pixel_layer(b,x,y,h,bv,bh,bt);
            const bool vgrid=x==51||x==102||x==153;
            const unsigned composed=bt!=no_row&&y>=bt&&y<bt+6?3:b.contains(y)?2:
                bv||y==bh?3:vgrid||y==(h-1)/4||y==2*(h-1)/4||y==3*(h-1)/4?1:0;
            assert(composed==next);
            assert((d.contains(y)?composed:old)==next);
            if(full)assert(d.contains(y));
        }
    }
    ColumnRun a,b;a.reset();b.reset();a.add(100,105);b.add(102,108);
    auto d=dirty_rows(a,b,176,false,false,false,no_row,no_row,no_row,no_row);
    assert(d.lo==100&&d.hi==108);
    d=dirty_rows(a,a,176,false,false,false,no_row,no_row,no_row,no_row);assert(d.lo==no_row);
    KeypadTouch t;
    t.start(4);t.start(4);assert(t.end()==4&&t.end()==15);
    t.start(4);t.move(153,90);assert(t.end()==4); // gutter drift
    t.start(4);t.move(160,90);assert(t.end()==4); // never reassign
    t.start(4);t.move(-100,-100);t.start(13);assert(t.end()==4); // bad Move / duplicate Start
    t.start(13);t.move(200,60);assert(t.end()==13); // explicit OK press, native release semantics
    t.start(14);assert(t.end()==14);
    t.start(15);t.start(4);assert(t.end()==15); // gutter cannot arm on duplicate
    t.start(4);t.reset();assert(t.end()==15);
    KeypadEntry e;e.prefill(100000000);
    for(unsigned i=0;i<2;++i){t.start(4);t.start(4);t.move(-1,-1);e.key(t.end());e.key(t.end());}
    assert(e.length==2&&e.hz()==55000000);
    std::cout<<"F5F4_PARTIAL_RASTER_TOUCH_HOST_PASS pixels "<<partial<<"/"<<total<<"\n";
}
