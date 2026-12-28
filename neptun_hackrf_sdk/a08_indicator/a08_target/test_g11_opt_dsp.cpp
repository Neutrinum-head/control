// SPDX-License-Identifier: GPL-2.0-or-later
// Standalone deterministic oracle, built twice by check_g11_opt_dsp.py.
#include "band_moments.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
using namespace neptun_indicator;
namespace d=band_moments;
namespace fir=fir_decimate2;
static IQ8 x[2048];
static IQ8 read_iq(unsigned i){assert(i<2048);return x[i];}
static uint32_t seed=0x311d125u;
static uint32_t rng(){seed^=seed<<13;seed^=seed>>17;return seed^=seed<<5;}
static unsigned blocks,outputs;
static void emit(uint64_t v){
    std::printf("%llu ",static_cast<unsigned long long>(v));
}
static void emit_float(float v){
    uint32_t u;
    std::memcpy(&u,&v,4);
    emit(u);
}
static void check_fir(){
    for(unsigned end=30;end<2048;end+=2){
        const auto pair=fir::output(read_iq,end);
        int64_t i=0,q=0;
        for(unsigned k=0;k<31;++k){
            const unsigned off=k>15?k-15:15-k;
            const int c=!off?16384:(off&1)?fir::side[off/2]:0;
            i+=int64_t(c)*x[end-k].i;
            q+=int64_t(c)*x[end-k].q;
        }
        assert(pair.i==float(i)/32768&&pair.q==float(q)/32768);
        ++outputs;
    }
}
static d::Workspace w;
static void run(uint32_t rate,uint32_t width,bool dec,int bin=0,int offset=0,bool shared=false){
    fractional_moments::Block b{};
    rf_diag::Stats diag{},raw{};
    uint32_t rails=0;
    for(auto v:x){
        raw.rails+=v.i==-128||v.i==127||v.q==-128||v.q==127;
        raw.sum_i+=v.i;raw.sum_q+=v.q;
        const uint32_t p=int(v.i)*v.i+int(v.q)*v.q;
        raw.sum_power+=p;
        if(raw.peak_power<p)raw.peak_power=p;
    }
    const bool ok=d::measure(w,read_iq,width,b,bin,&rails,rate,&diag,dec,nullptr,
                              simple_demod::Mode::Off,offset,shared?&raw:nullptr);
    if(diag.rate){
        assert(rails==raw.rails&&diag.rails==raw.rails);
        assert(diag.sum_i==raw.sum_i&&diag.sum_q==raw.sum_q);
        assert(diag.sum_power==raw.sum_power&&diag.peak_power==raw.peak_power);
        if(rails)assert(!ok);
    }
    emit(ok);emit(rails);emit(diag.rate);emit(uint32_t(diag.sum_i));emit(uint32_t(diag.sum_q));
    emit(diag.sum_power);emit(diag.peak_power);emit(diag.rails);
    emit(b.sum_power);emit(b.sum_envelope_squared);emit(b.count);emit(b.sum_envelope);
    emit(b.rail_count);emit(b.peak_power);emit(w.width);emit(w.rate);
    for(const auto& s:{w.first,w.second}){
        for(float f:{s.b,s.a1,s.a2,s.i1,s.i2,s.q1,s.q2})emit_float(f);
    }
    std::puts("");++blocks;
}
int main(){
    unsigned pairs=0;
    for(int i=-128;i<=127;++i)for(int q=-128;q<=127;++q){
        assert((unsigned(i+127)>253u||unsigned(q+127)>253u)==(i==-128||i==127||q==-128||q==127));
        x[pairs%2048]={int8_t(i),int8_t(q)};
        if(++pairs%2048==0){check_fir();run(20000000,200000,true);}
    }
    for(unsigned mode=0;mode<32;++mode){
        unsigned pos=0;
        for(auto& v:x){
            switch(mode){
                case 0:v={0,0};break;
                case 1:v={37,-83};break;
                case 2:v={-128,127};break;
                case 3:v={int8_t(pos%2?126:-127),-127};break;
                case 4:case 5:case 6:case 7:
                    v=pos==(mode==4?0u:mode==5?2047u:mode==6?31u:30u)?IQ8{-128,1}:IQ8{};break;
                default:v={int8_t(int(rng()%253)-126),int8_t(int(rng()%253)-126)};
            }
            ++pos;
        }
        check_fir();
        for(uint32_t rate:{5000000u,10000000u,20000000u}){
            const auto lo=(rate+255)/256,cut=rate/32;
            for(auto width:{lo-1,lo,cut-1,cut,cut+1,rate/2}){
                run(rate,width,false);
                run(rate,width,true);
                run(rate,width,true);
            }
            for(int sign:{-1,1}){
                run(rate,cut,false,sign*256);
                run(rate,cut,false,0,sign*12345,true);
                run(rate,cut,true,sign*256);
            }
        }
        run(20000000,15000000,false);
    }
    std::fprintf(stderr,"C8=%u FIR=%u blocks=%u\n",pairs,outputs,blocks);
}
