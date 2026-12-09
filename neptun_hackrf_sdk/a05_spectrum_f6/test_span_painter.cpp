// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <iostream>
#include "../neptun_core/trace_tools.hpp"
#include "plot_columns.hpp"
int main(){
 using namespace neptun_a05;
 assert(plot_message_rows("","")==0);
 assert(plot_message_rows("RX NO DATA","RING E4")==0);
 assert(plot_message_rows("RX DMA ERROR","RING E5")==0);
 assert(plot_message_rows("RX FRAME INVALID","RING E7")==0);
 assert(plot_message_rows("CSV CAPTURE / RX","")==0);
 assert(plot_message_rows("","CAL -040.0 dBm")==0);
 assert(plot_message_rows("CSV COMPARE / WHITE REF","F7_0047.csv")==0);
 assert(plot_message_rows("CSV EXPORT / RF OFF","50%")==0);
 uint32_t rng=123;
 auto rnd=[&](){rng=rng*1664525u+1013904223u;return rng>>16;};
 // Reference colors use distinct IDs, even when hardware colors coincide.
 const unsigned palette[]={0,1,2,3,4,5,6,7,8};
 for(unsigned i=0;i<50000;++i){
    const unsigned h=16+rnd()%193;
    ColumnRun live,ref,dirty;live.reset();ref.reset();dirty.reset();
    auto interval=[&](ColumnRun& r){const unsigned a=rnd()%h,b=rnd()%h;r.add(a<b?a:b,a<b?b:a);};
    if(rnd()%2)interval(live);
    if(rnd()%2)interval(ref);
    interval(dirty);
    const unsigned v=rnd()%4,h1=rnd()%2?rnd()%h:no_row,h2=rnd()%2?rnd()%h:no_row,tick=rnd()%2?rnd()%h:no_row;
    const bool grid=rnd()%2,reference=rnd()%2;
    unsigned out[plot_max_height];for(auto& x:out)x=99;
    paint_column(out,palette,dirty,live,reference?&ref:nullptr,h,grid,v,h1,h2,tick);
    for(unsigned y=0;y<h;++y){
        if(y<dirty.lo||y>dirty.hi){assert(out[y]==99);continue;}
        const auto layer=overlay_layer(live,y,v,h1,tick);
        const unsigned expected=v==3?PeakInk:v==1?M1Ink:layer==4?M2Ink:layer==5?H1Ink:y==h2?H2Ink:
            layer==3?PeakInk:layer==2?LiveInk:reference&&ref.contains(y)?ReferenceInk:
            grid||y==(h-1)/4||y==2*(h-1)/4||y==3*(h-1)/4?GridInk:Background;
        assert(out[y]==expected);
    }
 }
 std::cout<<"F6 SPAN PAINTER PIXEL EQUIVALENCE HOST PASS\n";
}
