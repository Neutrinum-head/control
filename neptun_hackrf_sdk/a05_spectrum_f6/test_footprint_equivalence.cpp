// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdint>
#include <iostream>
#include "channel_config.hpp"
#define neptun_config previous_config
#include "reference_config_f6.hpp"
#undef neptun_config
#include "spectrum_module_f6.hpp"
#define neptun_module legacy_module
#include "../spectrum_module/spectrum_module.hpp"
#undef neptun_module
bool old_valid(const neptun_config::Channel& c){
    using namespace neptun_config;
    return c.stop_khz<=max_khz&&c.stop_khz>c.start_khz&&
        c.stop_khz-c.start_khz>=min_span&&valid_step(c.step_khz)&&
        c.lna<=40&&c.lna%8==0&&c.vga<=62&&c.vga%2==0&&c.amp<=1&&c.hann<=2&&c.fft_shift<=3&&
        (c.average==1||c.average==2||c.average==4||c.average==8)&&
        (c.depth==40||c.depth==60||c.depth==80);
}
int main(){
    uint32_t rng=7;
    auto rand=[&](){rng=rng*1664525u+1013904223u;return rng;};
    for(unsigned i=0;i<30000;++i){
        neptun_config::Channel c;
        c.start_khz=rand()%7100001u;c.stop_khz=rand()%7100001u;
        if(i&1){c.start_khz=100000;c.stop_khz=100001+rand()%20000;}
        if(i%3==0)c.lna=rand()%65;
        if(i%5==0)c.fft_shift=rand()%6;
        if(i%7==0)c.average=rand()%10;
        if(i%11==0)c.step_khz=rand()%1000;
        assert(old_valid(c)==neptun_config::valid_request(c));
        assert(neptun_config::valid(c)==(old_valid(c)&&c.stop_khz-c.start_khz<=20000));
    }
    for(unsigned span:{1u,300u,625u,626u,1250u,1251u,2500u,2501u,5000u,5001u,20000u}){
        for(unsigned sh=0;sh<4;++sh){
            neptun_config::Channel a;previous_config::Channel b;
            a.start_khz=b.start_khz=100000;a.stop_khz=b.stop_khz=100000+span;a.fft_shift=b.fft_shift=sh;
            for(unsigned k=0;k<(256u<<sh);++k)assert(neptun_config::bin_offset(a,k)==previous_config::bin_offset(b,k));
        }
    }
    for(unsigned i=0;i<30000;++i){
        neptun_config::Channel a;previous_config::Channel b;
        a.start_khz=b.start_khz=rand()%7100001u;a.stop_khz=b.stop_khz=rand()%7100001u;
        if(i&1){a.start_khz=b.start_khz=100000;a.stop_khz=b.stop_khz=100001+rand()%20000;}
        if(i%7==0)a.average=b.average=rand()%10;
        const unsigned f=rand()%11;const int d=i%2?1:-1;
        if(i%3){neptun_config::edit_draft(a,f,d);previous_config::edit_draft(b,f,d);}
        else{neptun_config::edit(a,f,d);previous_config::edit(b,f,d);}
        assert(a.start_khz==b.start_khz&&a.stop_khz==b.stop_khz&&a.step_khz==b.step_khz&&
            a.lna==b.lna&&a.vga==b.vga&&a.amp==b.amp&&a.hann==b.hann&&a.average==b.average&&a.depth==b.depth&&a.fft_shift==b.fft_shift);
    }
    for(unsigned i=0;i<80;++i){
        neptun_module::Grid a;legacy_module::Grid b;
        const unsigned fft=256u<<(i%4),fs=20000000u>>(i%5);
        const int64_t lo=100000000,hi=lo+1+rand()%(5*fs);
        assert(a.configure(lo,hi,7100000000LL,fs,fft,fs/2)==b.configure(lo,hi,7100000000LL,fs,fft,fs/2));
        assert(a.count()==b.count()&&a.step()==b.step());
        neptun_module::Column x[205];legacy_module::Column y[205];
        neptun_module::Trace t;legacy_module::Trace u;
        assert(t.configure(a,x,205)&&u.configure(b,y,205)&&t.begin_pass()&&u.begin_pass());
        uint8_t values[2048]{};
        for(uint64_t j=0;j<a.count();++j){
            neptun_module::Tile at;legacy_module::Tile bt;
            assert(a.tile(j,at)&&b.tile(j,bt)&&at.center_hz==bt.center_hz&&at.first==bt.first&&at.end==bt.end);
            for(unsigned k=0;k<fft;++k){values[k]=uint8_t(rand()%81);assert(a.bin(at,k)==b.bin(bt,k));}
            assert(t.accept(j,values,fft)&&u.accept(j,values,fft));
        }
        assert(t.complete()&&u.complete());
        for(unsigned k=0;k<205;++k)assert(x[k].valid==y[k].valid&&x[k].level==y[k].level&&x[k].generation==y[k].generation&&x[k].frequency==y[k].frequency);
    }
    // Compare every progressively committed column, including stale columns
    // from the previous pass, equal maxima, floor and rejected tiles.
    unsigned checked=0;
    for(unsigned fft:{256u,512u,1024u,2048u})
    for(uint64_t span:{1ull,20000000ull,21000000ull,50000000ull,1000000000ull,5000000000ull,7099000000ull})
    for(unsigned width:{1u,205u}){
        neptun_module::Grid a;legacy_module::Grid b;
        const int64_t lo=1000000,hi=lo+span;
        assert(a.configure(lo,hi,7100000000LL,20000000,fft,15000000));
        assert(b.configure(lo,hi,7100000000LL,20000000,fft,15000000));
        neptun_module::Column x[205];legacy_module::Column y[205];
        neptun_module::Trace t;legacy_module::Trace u;
        assert(t.configure(a,x,width)&&u.configure(b,y,width));
        auto equal=[&](){
            assert(t.complete()==u.complete()&&t.collecting()==u.collecting()&&t.generation()==u.generation());
            for(unsigned k=0;k<width;++k){
                assert(x[k].valid==y[k].valid&&x[k].level==y[k].level&&x[k].generation==y[k].generation&&x[k].frequency==y[k].frequency);
                ++checked;
            }
        };
        uint8_t values[2048]{};
        for(unsigned pass=0;pass<2;++pass){
            assert(t.begin_pass()&&u.begin_pass());
            for(uint64_t j=0;j<a.count();++j){
                for(unsigned k=0;k<fft;++k)values[k]=uint8_t(pass?rand()%81:(k/16)%5);
                if(j==0){
                    const auto saved=values[fft-1];values[fft-1]=81;
                    assert(!t.accept(j,values,fft)&&!u.accept(j,values,fft));equal();
                    values[fft-1]=saved;
                }
                assert(t.accept(j,values,fft)&&u.accept(j,values,fft));equal();
            }
            assert(t.complete()&&u.complete());
        }
    }
    // F10a actual target type, not the legacy host fallback.
    for(unsigned rate:{1250000u,2500000u,5000000u,10000000u,20000000u})
    for(unsigned sh=0;sh<4;++sh)
    for(unsigned span:{1u,625u,626u,1250u,20001u,50000u,1000000u,5000000u,7100000u})
    for(unsigned width:{rate,rate/2u,10000000u,15000000u,1000u,3000u}){
        neptun_module::Grid a;legacy_module::Grid b;
        const unsigned fft=256u<<sh,lo=span==7100000u?0u:7100000u-span;
        const bool x=neptun_config::configure_grid(a,lo,lo+span,rate,fft,width,0);
        const bool y=b.configure(int64_t(lo)*1000,int64_t(lo+span)*1000,7100000000LL,rate,fft,width);
        assert(x==y);
        if(x){
            assert(a.count()==b.count()&&a.step()==b.step()&&a.low()==b.low()&&a.high()==b.high());
            for(uint64_t i:{uint64_t(0),a.count()/2,a.count()-1}){
                neptun_module::Tile t;legacy_module::Tile u;
                assert(a.tile(i,t)==b.tile(i,u));
                assert(t.low_hz==u.low_hz&&t.high_hz==u.high_hz&&t.center_hz==u.center_hz&&t.first==u.first&&t.end==u.end);
                for(unsigned k:{0u,fft/2,fft-1})assert(a.bin(t,k)==b.bin(u,k));
            }
        }
        assert(neptun_mk::dense_span(span,rate,sh)==(uint64_t(span)*1000u*fft>=uint64_t(rate)*205u));
    }
    std::cout<<"F10A KHZ GRID AND DENSE THRESHOLD DIFFERENTIAL PASS\n";
    // F11c: genuine measured bins, not interpolated samples. Independent
    // exact 1/2048-Hz oracle of half-open crop and peak-per-column.
    unsigned zoom_cases=0;
    uint64_t zoom_bins=0;
    for(unsigned span=10;span<=625;++span)
    for(unsigned sh=0;sh<4;++sh)
    for(unsigned lo:{0u,100000u,7100000u-span}){
        neptun_config::Channel c;c.start_khz=lo;c.stop_khz=lo+span;c.fft_shift=sh;
        const unsigned n=256u<<sh,fs=1250000u;
        assert(neptun_config::valid_live_request(c)&&neptun_config::sample_rate(c)==fs);
        neptun_module::Grid grid;
        assert(neptun_config::configure_grid(grid,lo,lo+span,fs,n,neptun_config::sweep_width(c,false),0));
        neptun_module::Tile tile{};
        assert(grid.count()==1&&grid.tile(0,tile)&&tile.center_hz==int64_t(lo)*1000+int64_t(span)*500);
        const int64_t low=int64_t(lo)*1000*2048,extent=int64_t(span)*1000*2048,step=int64_t(fs)*2048/n;
        assert(grid.step()==step&&grid.low()==low&&grid.high()==low+extent);
        neptun_module::Column actual[205]{},expected[205]{};
        uint8_t bins[2048]{};
        unsigned first=n,end=n;
        for(unsigned k=0;k<n;++k){
            bins[k]=uint8_t(rand()%81);
            const int64_t f=low+extent/2+(int64_t(k)-int64_t(n/2))*step;
            assert(grid.bin(tile,k)==f);
            if(f<low||f>=low+extent)continue;
            if(first==n)first=k;
            end=k+1;
            ++zoom_bins;
            auto& col=expected[(f-low)*205/extent];
            if(!col.valid||bins[k]>col.level){col.valid=true;col.frequency=f;col.level=bins[k];}
        }
        assert(first<n&&tile.first==first&&tile.end==end);
        neptun_module::Trace trace;
        assert(trace.configure(grid,actual,205)&&trace.begin_pass()&&trace.accept(0,bins,n)&&trace.complete());
        for(unsigned x=0;x<205;++x){
            assert(actual[x].valid==expected[x].valid);
            if(expected[x].valid)assert(actual[x].frequency==expected[x].frequency&&actual[x].level==expected[x].level&&actual[x].generation==trace.generation());
        }
        assert(neptun_mk::dense_span(span,fs,sh)==(uint64_t(span)*1000*n>=uint64_t(fs)*205));
        ++zoom_cases;
    }
    unsigned peak_geometry=0;
    for(unsigned span=10;span<=20000;++span)for(unsigned sh=0;sh<4;++sh){
        neptun_config::Channel c;c.start_khz=100000;c.stop_khz=c.start_khz+span;c.fft_shift=sh;
        const auto n=neptun_config::fft_size(c),fs=neptun_config::sample_rate(c);
        neptun_module::Grid grid;neptun_module::Tile tile{};
        assert(neptun_config::configure_grid(grid,c.start_khz,c.stop_khz,fs,n,neptun_config::sweep_width(c,false),0));
        assert(grid.count()==1&&grid.tile(0,tile)&&tile.first<tile.end);
        for(unsigned k:{tile.first,tile.end-1}){
            assert(neptun_config::bin_included(c,k));
            assert(neptun_config::rounded_peak_hz(c,grid.bin(tile,k))==neptun_config::bin_hz(c,k));
        }
        if(tile.first)assert(!neptun_config::bin_included(c,tile.first-1));
        if(tile.end<n)assert(!neptun_config::bin_included(c,tile.end));
        ++peak_geometry;
    }
    assert(peak_geometry==79964);
    for(unsigned span:{10u,626u,1251u,2501u,5001u,20000u})
    for(unsigned sh=0;sh<4;++sh)for(unsigned lo:{0u,100000u,7100000u-span}){
        neptun_config::Channel c;c.start_khz=lo;c.stop_khz=lo+span;c.fft_shift=sh;
        const auto n=neptun_config::fft_size(c),fs=neptun_config::sample_rate(c);
        neptun_module::Grid grid;neptun_module::Tile tile{};
        assert(neptun_config::configure_grid(grid,lo,lo+span,fs,n,neptun_config::sweep_width(c,false),0)&&grid.tile(0,tile));
        for(unsigned k=0;k<n;++k)assert(neptun_config::rounded_peak_hz(c,grid.bin(tile,k))==neptun_config::bin_hz(c,k));
    }
    std::cout<<"F13 EXACT PEAK GEOMETRY PASS "<<peak_geometry<<" span/FFT cases\n";
    assert(zoom_cases==7392);
    std::cout<<"F11C EXACT NATIVE ZOOM PASS "<<zoom_cases<<" cases "<<zoom_bins<<" included bins\n";
    // Generic odd-width / clipped edges, plus exact stock geometry. The
    // immutable legacy implementation independently binary-searches bins
    // on each tile; compare every resulting endpoint, not only count.
    unsigned tile_checks=0;
    for(unsigned i=0;i<10000;++i){
        neptun_module::Grid a;legacy_module::Grid b;
        const uint32_t fft=2u<<(rand()%11);
        const uint32_t rate=fft*(1u+rand()%1000u);
        const uint32_t width=rate/fft*(1u+rand()%fft);
        const int64_t lo=rand()%7000000000ULL;
        const int64_t hi=lo+1+rand()%(5*width);
        const bool x=a.configure(lo,hi,7100000000LL,rate,fft,width);
        const bool y=b.configure(lo,hi,7100000000LL,rate,fft,width);
        assert(x==y);
        if(!x)continue;
        assert(a.count()==b.count());
        for(uint64_t j=0;j<a.count();++j){
            neptun_module::Tile at;legacy_module::Tile bt;
            assert(a.tile(j,at)==b.tile(j,bt));
            assert(at.low_hz==bt.low_hz&&at.high_hz==bt.high_hz&&at.center_hz==bt.center_hz&&at.first==bt.first&&at.end==bt.end);
            ++tile_checks;
        }
    }
    std::cout<<"F10D CACHED TILE BOUNDS DIFFERENTIAL PASS "<<tile_checks<<" tiles\n";
    for(uint32_t k:{0u,1u,7100000u,14200000u,34359738u,34359739u,UINT32_MAX})
        assert(neptun_mk::khz_hz(k)==int64_t(k)*1000);
    for(unsigned i=0;i<100000;++i){
        const uint32_t k=rand();
        assert(neptun_mk::khz_hz(k)==int64_t(k)*1000);
        neptun_config::Channel a,b;
        a.start_khz=b.start_khz=rand()%7100000u;
        a.stop_khz=b.stop_khz=a.start_khz+1;
        a.step_khz=1;b.step_khz=100;
        assert(neptun_config::same_settings(a,b));
        uint8_t controls[7];neptun_config::write_controls(controls,b);
        controls[i%7]^=1;
        neptun_config::read_controls(b,controls);
        assert(!neptun_config::same_settings(a,b));
    }
    std::cout<<"F10B EXACT KHZ AND CONTROL EQUALITY PASS\n";
    std::cout<<"F4-F6 grouped exact raster progressive PASS: "<<checked<<" column comparisons\n";
    std::cout<<"F6 SHARED CONTROL AND GEOMETRY DIFFERENTIAL PASS\n";
}
