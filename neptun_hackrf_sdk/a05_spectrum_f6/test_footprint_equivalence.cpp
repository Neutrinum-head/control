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
    std::cout<<"F6 SHARED CONTROL AND GEOMETRY DIFFERENTIAL PASS\n";
}
