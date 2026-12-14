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
 // Archive-only trace is white. At an identical live/reference coordinate,
 // alternating columns expose both colors without changing marker precedence.
 {ColumnRun live,ref,dirty;live.reset();ref.reset();dirty.reset();
  live.add(6,9);ref.add(8,12);dirty.add(0,15);unsigned out[16]{};
  paint_column(out,palette,dirty,live,nullptr,16,false,0,no_row,no_row,no_row,true,false);
  assert(out[6]==ReferenceInk&&out[9]==ReferenceInk);
  paint_column(out,palette,dirty,live,&ref,16,false,0,no_row,no_row,no_row,false,false);
  assert(out[6]==LiveInk&&out[8]==LiveInk&&out[12]==ReferenceInk);
  paint_column(out,palette,dirty,live,&ref,16,false,0,no_row,no_row,no_row,false,true);
  assert(out[6]==LiveInk&&out[8]==ReferenceInk&&out[12]==ReferenceInk);
  paint_column(out,palette,dirty,live,&ref,16,false,0,8,no_row,no_row,false,true);
  assert(out[8]==H1Ink);
 }
 std::cout<<"F15 ARCHIVE WHITE / COMPARE OVERLAP PASS\n";
 // Header cache uses the same padded output, color/full invalidation and
 // equality rule, including empty and truncated messages.
 char cache[29]{},expected[29]{};
 uint32_t seed=0x12345678u;
 for(unsigned trial=0;trial<10000;++trial){
    seed=seed*1664525u+1013904223u;
    const unsigned n=1u+(seed%29u),len=(seed>>8)%40u;
    char input[40];
    for(unsigned j=0;j<40;++j)input[j]=char('A'+((seed>>((j%4)*8))+j)%26);
    const bool full=(trial%7u)==0;
    bool changed=full;
    for(unsigned j=0;j<n;++j){const char c=j<len?input[j]:' ';if(expected[j]!=c)changed=true;expected[j]=c;}
    assert(cache_line(cache,n,input,len,full)==changed);
    for(unsigned j=0;j<29;++j)assert(cache[j]==expected[j]);
    assert(!cache_line(cache,n,input,len,false));
 }
 std::cout<<"F10C HEADER CACHE DIFFERENTIAL PASS\n";
 std::cout<<"F6 SPAN PAINTER PIXEL EQUIVALENCE HOST PASS\n";
}
