// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <iostream>
#include <limits>
#include "frequency_range.hpp"
#include "trace_tools.hpp"
using namespace neptun_core;
static void test_frequency(){
    constexpr Hz hi=7100000000LL;
    FrequencyRange r{1234000000,1236000000};
    assert(edit_range(r,FrequencyField::CenterTwice,2469138000LL,0,hi)==EditResult::Ok);
    assert(r.start==1233569000&&r.stop==1235569000&&r.center2()==2469138000LL);
    assert(edit_range(r,FrequencyField::Span,1000000,0,hi)==EditResult::Ok);
    assert(r.span()==1000000&&r.center2()==2469138000LL);
    assert(edit_range(r,FrequencyField::Start,0,0,hi)==EditResult::Ok);
    assert(edit_range(r,FrequencyField::Stop,hi,0,hi)==EditResult::Ok);
    assert(r.span()==hi&&r.center2()==hi);
    const auto old=r;
    assert(edit_range(r,FrequencyField::Span,hi+1,0,hi)==EditResult::OutsideDomain);
    assert(edit_range(r,FrequencyField::CenterTwice,hi+2,0,hi)==EditResult::OutsideDomain);
    assert(edit_range(r,FrequencyField::Stop,0,0,hi)==EditResult::InvalidRange);
    assert(edit_range(r,FrequencyField::Start,-1,0,hi)==EditResult::OutsideDomain);
    assert(r.start==old.start&&r.stop==old.stop);
    r={100,101};assert(r.center2()==201);
    assert(edit_range(r,FrequencyField::CenterTwice,203,0,hi)==EditResult::Ok);
    assert(r.start==101&&r.stop==102);
    assert(edit_range(r,FrequencyField::Span,2,0,hi)==EditResult::HalfHzConflict);
    assert(r.start==101&&r.stop==102);
    assert(edit_range(r,FrequencyField::Span,3,0,hi)==EditResult::Ok);
    assert(r.start==100&&r.stop==103);
    assert(edit_range(r,FrequencyField::CenterTwice,std::numeric_limits<Hz>::max(),0,hi)==EditResult::OutsideDomain);
    assert(edit_range(r,FrequencyField::Span,std::numeric_limits<Hz>::min(),0,hi)==EditResult::InvalidRange);
    assert(!valid_range(r,0,std::numeric_limits<Hz>::max()));
}
static void test_trace(){
    constexpr size_t width=205;
    for(unsigned fft:{256u,512u,1024u,2048u}){
        for(int64_t span:{1000000LL,10000000LL,20000000LL}){
            neptun_module::Grid g;
            assert(g.configure(99000000-span/2,99000000+span/2,7100000000LL,20000000,fft,20000000));
            Column columns[width]{};neptun_module::Trace t;
            assert(t.configure(g,columns,width)&&t.begin_pass());
            uint8_t bins[2048]{};
            for(unsigned k=0;k<fft;++k)bins[k]=uint8_t(k%81);
            assert(t.accept(0,bins,fft)&&t.complete());
            const bool dense=uint64_t(g.high()-g.low())>=uint64_t(g.step())*width;
            size_t points=0,lines=0,valid=0;
            for(auto& c:columns)if(c.valid)++valid;
            visit_trace(columns,width,g.step(),dense,
                [&](size_t,uint8_t){++points;},
                [&](size_t x,uint8_t,size_t xx,uint8_t){assert(xx>x);++lines;},
                [](Frequency,Frequency){return true;});
            assert(valid&&points==1&&lines+1==valid);
        }
    }
    Column c[8]{};
    c[0]={100,1,0,true};c[3]={110,1,40,true};c[7]={120,2,70,true};
    assert(connect_columns(c[0],0,c[3],3,10,false,true));
    assert(!connect_columns(c[0],0,c[3],3,10,false,false));
    assert(!connect_columns(c[3],3,c[7],7,10,false,true));
    c[7].generation=1;c[7].frequency=130;
    assert(!connect_columns(c[3],3,c[7],7,10,false,true));
    c[7].frequency=120;
    assert(connect_columns(c[3],3,c[7],7,10,false,true));
    size_t points=0,lines=0;
    visit_trace(c,8,10,false,[&](size_t,uint8_t){++points;},
        [&](size_t,uint8_t,size_t,uint8_t){++lines;},
        [](Frequency a,Frequency b){return !(a==110&&b==120);});
    assert(points==2&&lines==1);
    Peak a{},b{};assert(nearest_marker(c,8,105,a)&&a.sample.frequency==100&&a.sample.level==0);
    assert(nearest_marker(c,8,116,b)&&b.sample.frequency==120);
    Delta d{};assert(delta_marker(a,b,d)&&d.frequency==20&&d.level_db==70&&d.same_generation);
    b.sample.generation=2;assert(delta_marker(b,a,d)&&d.frequency==-20&&d.level_db==-70&&!d.same_generation);
    int db=0;assert(horizontal_delta(b,-30,db)&&db==20);
    assert(!horizontal_delta(b,-81,db));
}
static void test_raster(){
    for(unsigned y0=0;y0<60;y0+=7)for(unsigned y1=0;y1<60;y1+=5){
        for(unsigned dx=1;dx<=205;dx+=17){
            unsigned n=0,last_lo=0,last_hi=0;
            assert(raster_line(0,y0,dx,y1,[&](unsigned x,unsigned lo,unsigned hi){
                assert(x==n&&lo<=hi&&hi<60);
                if(!n)assert(lo==y0&&hi==y0);
                else assert(lo<=last_hi+1&&hi+1>=last_lo);
                last_lo=lo;last_hi=hi;++n;
            }));
            assert(n==dx+1&&last_lo<=y1&&last_hi>=y1);
        }
    }
    unsigned count=0;
    assert(raster_line(5,20,5,3,[&](unsigned x,unsigned lo,unsigned hi){++count;assert(x==5&&lo==3&&hi==20);}));
    assert(count==1);
    assert(!raster_line(6,0,5,0,[](unsigned,unsigned,unsigned){}));
}
int main(){
    test_frequency();test_trace();test_raster();
    std::cout<<"NEPTUN_A05_CORE_HOST_PASS frequency/trace/raster/marker/delta\n";
}
