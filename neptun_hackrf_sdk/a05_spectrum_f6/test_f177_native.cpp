// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>
#include <algorithm>
#define NEPTUN_F177_NATIVE32 1
#include "spectrum_module_f6.hpp"
#define neptun_module f176_module
#include "baseline.hpp"
#undef neptun_module
using neptun_module::Grid;
using neptun_module::Tile;
using neptun_module::Frequency;
struct Run {unsigned col,peak;uint8_t level;
    bool operator==(const Run& o)const{return col==o.col&&peak==o.peak&&level==o.level;}};
static void emit(void* ctx,unsigned col,unsigned peak,uint8_t level){
    static_cast<std::vector<Run>*>(ctx)->push_back({col,peak,level});
}
int main(){
    std::mt19937 rng(0xf177);uint64_t grids=0,tiles=0,bins=0,frames=0,cols=0,checks=0;
    auto grid_check=[&](uint32_t lo,uint32_t hi,uint32_t rate,unsigned fft,uint32_t width){
        Grid a;f176_module::Grid b;
        const bool x=a.configure_praline(lo,hi,rate,fft,width),y=b.configure_praline(lo,hi,rate,fft,width);
        assert(x==y);++checks;if(!x)return;
        ++grids;assert(a.count()==b.count()&&a.low()==b.low()&&a.high()==b.high()&&a.step()==b.step()&&a.fft()==b.fft());
        Tile ta{};f176_module::Tile tb{};assert(!a.tile(a.count(),ta)&&!a.tile(UINT64_MAX,ta));
        for(uint64_t i:{uint64_t(0),a.count()/2,a.count()-1,uint64_t(rng()%a.count())}){
            assert(a.tile(i,ta)&&b.tile(i,tb));assert(ta.low_hz==tb.low_hz&&ta.high_hz==tb.high_hz&&ta.center_hz==tb.center_hz&&ta.first==tb.first&&ta.end==tb.end);++tiles;
            for(unsigned k:{0u,fft/2,fft-1,ta.first,ta.end}){assert(a.bin(ta,k)==b.bin(tb,k));if(i<(1u<<21)&&k<fft)assert(a.key_frequency(uint32_t(i)*2048u+k)==b.bin(tb,k));++bins;}
        }
    };
    const uint32_t rates[]={1250000u,2500000u,5000000u,10000000u,20000000u};
    for(unsigned fft:{256u,512u,1024u,2048u})for(uint32_t rate:rates)for(unsigned j=0;j<2000;++j){
        uint32_t lo=rng()%7100000u,hi=lo+1+rng()%(7100000u-lo);
        if(j%4==0){lo=0;hi=7100000;}if(j%4==1){lo=7099999;hi=7100000;}
        grid_check(lo,hi,rate,fft,j%3==0?rate:j%3==1?rate/2:rate/4*3);
    }
    for(unsigned j=0;j<40000;++j){uint32_t lo=rng()%7100000u,rate=(1+rng()%20000)*1000u;
        grid_check(lo,lo+1+rng()%(7100000u-lo),rate,256u<<(rng()%4),rate);}
    for(unsigned j=0;j<10000;++j)grid_check(rng()%7100001u,rng()%7100001u,rng()%21000000u,1u<<(rng()%13),rng()%21000000u);
    for(unsigned fft:{256u,512u,1024u,2048u})for(unsigned j=0;j<2500;++j){
        const uint32_t rate=j%4==0?(1+rng()%20000)*1000u:rates[rng()%5];
        const uint32_t width=j%3==0?rate:rate/1000u%4==0?rate/4*3:rate;
        uint32_t lo=rng()%7100000u,hi=lo+1+rng()%(7100000u-lo);
        if(j%4==0){lo=0;hi=7100000;}if(j%4==1){lo=7099999;hi=7100000;}
        Grid g;f176_module::Grid old;
        assert(g.configure_praline(lo,hi,rate,fft,width)&&old.configure_praline(lo,hi,rate,fft,width));
        unsigned index=rng()%g.count();Tile t;f176_module::Tile ref;assert(g.tile(index,t)&&old.tile(index,ref));
        uint8_t values[2048];for(unsigned k=0;k<fft;++k)values[k]=j%7==0?80:uint8_t(rng()%81);
        unsigned start=t.first,end=t.end;
        if(end>start&&j%3==0){start+=rng()%(end-start);end=start+1+rng()%(end-start);}
        uint32_t vl=lo,vh=hi;
        if(j%3==1){vl=lo+rng()%(hi-lo);vh=vl+1+rng()%(hi-vl);}
        if(j%3==2){vl=0;vh=7100000;}
        std::vector<Run> expected,actual;
        for(unsigned k=start;k<end;++k){auto f=old.bin(ref,k);const auto low=Frequency(vl)*2048000,high=Frequency(vh)*2048000;
            if(f<low||f>=high)continue;
            unsigned c=unsigned((f-low)*205/(high-low));
            if(expected.empty()||expected.back().col!=c)expected.push_back({c,k-start,values[k]});
            else if(values[k]>expected.back().level)expected.back()={c,k-start,values[k]};
            ++bins;}
        neptun_module::project_runs(g,vl,vh,index,start,values+start,end-start,&actual,emit);
        assert(expected==actual);++frames;
    }
    // Exact production Trace API and state transitions, not just a microkernel.
    for(unsigned j=0;j<1000;++j){
        unsigned fft=256u<<(j%4);uint32_t rate=rates[j%5],width=j%2?rate:rate/2;
        uint32_t lo=rng()%6900000u,hi=lo+1+rng()%100000u;
        if(j%100==0){lo=0;hi=7100000;width=15000000;rate=20000000;}
        if(j%10==1){lo=7099999;hi=7100000;}
        Grid g;f176_module::Grid ref;assert(g.configure_praline(lo,hi,rate,fft,width)&&ref.configure_praline(lo,hi,rate,fft,width));
        neptun_module::Column a[205];f176_module::Column b[205];neptun_module::Trace x;f176_module::Trace y;
        assert(x.configure(g,a,205)&&y.configure(ref,b,205));
        auto equal=[&](){assert(x.collecting()==y.collecting()&&x.complete()==y.complete()&&x.generation()==y.generation());
            for(unsigned c=0;c<205;++c){assert(a[c].valid==b[c].valid&&a[c].level==b[c].level&&a[c].generation==b[c].generation&&a[c].frequency==b[c].frequency);++cols;}};
        for(unsigned pass=0;pass<2;++pass){assert(x.begin_pass()&&y.begin_pass());equal();uint8_t v[2048];
            for(uint64_t i=0;i<g.count();++i){for(unsigned k=0;k<fft;++k)v[k]=j%7==0?80:uint8_t(rng()%81);
                if(i==0){v[fft-1]=81;assert(!x.accept(i,v,fft)&&!y.accept(i,v,fft));equal();v[fft-1]=0;
                    assert(!x.accept(i+1,v,fft)&&!y.accept(i+1,v,fft));assert(!x.accept(i,nullptr,fft)&&!y.accept(i,nullptr,fft));equal();}
                assert(x.accept(i,v,fft)&&y.accept(i,v,fft));equal();++frames;
                if(pass==0&&j%3==0&&i==g.count()/2){x.freeze();y.freeze();equal();break;}
            }
            neptun_module::Peak p;f176_module::Peak q;assert(x.peak(p)==y.peak(q));if(p.sample.valid){assert(p.column==q.column&&p.sample.frequency==q.sample.frequency&&p.sample.level==q.sample.level);}
        }
    }
    std::printf("F17.7 NATIVE GRID/TRACE/PHASE PASS: %llu grids, %llu tiles, %llu bins, %llu frames, %llu column comparisons, %llu other checks\n",(unsigned long long)grids,(unsigned long long)tiles,(unsigned long long)bins,(unsigned long long)frames,(unsigned long long)cols,(unsigned long long)checks);
}
