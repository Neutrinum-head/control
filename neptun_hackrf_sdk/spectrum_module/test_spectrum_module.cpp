// SPDX-License-Identifier: GPL-2.0-or-later
#include "spectrum_module.hpp"
#include <cassert>
#include <iostream>
#include <vector>
using namespace neptun_module;

static void grid_test(int64_t lo,int64_t hi,unsigned n){
    Grid g;assert(g.configure(lo,hi,7100000000LL,20000000,n,10000000));
    const uint64_t want=(uint64_t(hi-lo)+9999999)/10000000;
    assert(g.count()==want);
    int64_t edge=lo;Frequency previous=0;bool seen=false;
    for(uint64_t i=0;i<g.count();++i){
        Tile t{};assert(g.tile(i,t));assert(t.low_hz==edge);
        assert(t.center_hz>=lo&&t.center_hz<hi);
        assert(t.first<=t.end&&t.end<=n);
        edge=t.high_hz;
        for(unsigned k=t.first;k<t.end;++k){
            auto hz=g.bin(t,k);
            assert(hz>=t.low_hz*units&&hz<t.high_hz*units);
            if(seen)assert(hz-previous==g.step());
            else assert(hz-g.low()<g.step());
            previous=hz;seen=true;
        }
    }
    assert(seen&&edge==hi&&g.high()-previous<=g.step());
    Tile t{};assert(!g.tile(g.count(),t));
}
static void trace_test(){
    Grid g;assert(g.configure(0,24,24,16,16,8));
    Column c[2]{};Trace trace;assert(trace.configure(g,c,2));
    uint8_t a[16]{};for(auto& x:a)x=20;
    assert(trace.begin_pass());
    assert(!trace.begin_pass());assert(!trace.accept(1,a,16));
    a[4]=70;assert(trace.accept(0,a,16)); // tone 0 Hz
    Peak p{};assert(!trace.peak(p)); // column not complete
    a[4]=20;a[11]=75; // tile1 bin11 -> 15 Hz, second column
    assert(trace.accept(1,a,16));
    assert(trace.peak(p)&&p.column==0&&p.sample.level==70&&p.sample.frequency==0);
    a[11]=20;assert(trace.accept(2,a,16));assert(trace.complete());
    assert(trace.peak(p)&&p.column==1&&p.sample.level==75&&p.sample.frequency==15*units);
    assert(trace.begin_pass());assert(trace.accept(0,a,16));
    assert(trace.peak(p)&&p.sample.level==75&&p.sample.generation==1);
    a[5]=81;assert(!trace.accept(1,a,16));
    assert(c[0].generation==1&&c[1].generation==1);
    a[5]=20;a[4]=30;assert(trace.accept(1,a,16));
    assert(c[0].generation==2&&c[0].level==30&&c[0].frequency==8*units);
    assert(trace.peak(p)&&p.column==1&&p.sample.level==75);
    trace.freeze();assert(!trace.collecting()&&!trace.complete());
    assert(trace.peak(p)&&p.sample.frequency==15*units&&p.sample.generation==1);
    assert(!trace.accept(2,a,16));
    assert(trace.begin_pass());a[4]=20;
    for(uint64_t i=0;i<g.count();++i)assert(trace.accept(i,a,16));
    assert(trace.complete()&&c[0].generation==3&&c[1].generation==3);
    assert(trace.peak(p)&&p.sample.level==20);
}
static void sparse_test(){
    Grid g;assert(g.configure(100,101,7100000000LL,20000000,256,10000000));
    Column c[198]{};Trace t;assert(t.configure(g,c,198)&&t.begin_pass());
    uint8_t a[256]{};a[128]=60;
    assert(t.accept(0,a,256)&&t.complete());
    Peak p{};assert(t.peak(p)&&p.sample.frequency==100*units&&p.sample.level==60);
    size_t valid=0;for(auto& v:c)valid+=v.valid;assert(valid==1);
    assert(!t.configure(g,c,0));
}
int main(){
    for(unsigned n:{256u,512u,1024u,2048u}){
        grid_test(20000000,178000000,n);
        grid_test(0,7100000000LL,n);
        grid_test(1234567,6000000001LL,n);
        grid_test(100,101,n);
        grid_test(89999999,90000001,n);
    }
    Grid g;assert(!g.configure(20,10,100,16,16,8));
    assert(!g.configure(0,100,90,16,16,8));
    assert(!g.configure(0,100,100,16,6,8)); // inexact coordinate unit
    assert(!g.configure(0,100,100,20,8,3)); // width not a whole number of bins
    trace_test();sparse_test();
    Layout one{},three{};
    assert(layout(240,304,28,1,0,8,16,one));
    assert(one.height==276&&one.plot_width==213&&one.plot_height==241);
    for(unsigned i=0;i<3;++i){
        assert(layout(240,304,28,3,i,8,16,three));
        assert(three.top==92*i&&three.height==92&&three.plot_height==57);
    }
    assert(!layout(240,304,28,3,3,8,16,three));
    assert(!layout(240,304,28,0,0,8,16,three));
    std::cout<<"NEPTUN_MODULE_HOST_PASS grid/trace/marker/stop/layout; sizeof(Column)="
             <<sizeof(Column)<<" sizeof(Grid)="<<sizeof(Grid)<<" sizeof(Trace)="<<sizeof(Trace)<<"\n";
}
