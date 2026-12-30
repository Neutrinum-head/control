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
#if defined(NEPTUN_D18_PROBE)
#include "rx_cycle.hpp"
#include <cmath>
namespace probe {
namespace rc=rx_cycle;
namespace diag=rf_diag;
using Block=fractional_moments::Block;
namespace bt {
struct Stamp {bool qualified;uint64_t end_us;};
enum class Capture {Complete,NoData};
}
namespace neptun_rx {
static auto& samples=x;
static bool ownership_fault=false;
static bool dma_inactive(){return true;}
static bool disable_asserted(){return true;}
}
struct Registers {unsigned CTRL_ENABLE{};} gpio;
static auto* LPC_SGPIO=&gpio;
static unsigned chTimeNow(){return 0;}
struct Channel {
    struct State {
        uint64_t max_age_us=20000;
        State& settings(){return *this;}
    } state;
};
struct Group {
#include "iq_source.inc"
    unsigned calls=0;
    uint32_t transaction_=12;
    uint64_t now_us=1000,step=0;
    diag::Stats last_diag_{};
    Block result{};
    bt::Stamp stamp(){const auto t=now_us;now_us+=step;return {true,t};}
    bool visit(unsigned index,uint32_t source,uint32_t rate,uint32_t width,
               int32_t shift=0,int32_t offset_hz=0,unsigned kind=3,bool geometry=true,unsigned blocks=1,
               uint64_t center=2400000000ULL){
        Channel item;auto* selected=&item;
        d::Workspace band{};
        const band_plan::Config rf{0,uint8_t(shift?2:0),0};
        const bool decimate=!offset_hz&&d::can_decimate(width,rate,shift);
        const bool scan=kind==5;
        const struct {uint64_t center;} plan{center};
        uint32_t rails=0;
        last_diag_={};
        auto measure_buffer=[&](Channel&,d::Workspace& w,const IQ8*,uint32_t width,uint32_t rate,
                int32_t shift,bool dec,uint32_t& r,Block& b,int32_t hz,const diag::Stats* raw){
            ++calls;
            return d::measure(w,read_iq,width,b,shift,&r,rate,&last_diag_,dec,nullptr,
                              simple_demod::Mode::Off,hz,raw);
        };
        auto acquire_finite=[&](Channel& c,d::Workspace& w,band_plan::Config,uint32_t rate,
                uint32_t width,int32_t shift,bool dec,uint32_t& r,Block& b,unsigned,bool){
            const bool ok=measure_buffer(c,w,x,width,rate,shift,dec,r,b,0,nullptr);
            last_diag_.capture_ms=4;
            return ok?bt::Capture::Complete:bt::Capture::NoData;
        };
#include "acquire.inc"
        if(acquire(result)!=bt::Capture::Complete)return false;
        assert(measured.end_us==cache_.stamp.end_us&&measured.qualified);
        if(source)assert(!last_diag_.capture_ms&&last_diag_.coverage==diag::coverage(1,1));
        return true;
    }
};
static bool gate(const band_plan::Visit& plan,uint64_t center,bool fast_visit,
                 bool audio=false,bool actual=true,bool cached=true){
    const struct {bool audio;} st{audio};
    const struct {band_plan::Config rf;} e{plan.rf};
    unsigned j=0,rate=plan.rate;
    uint64_t source_now=1000;
    auto cached_visit=[&](unsigned,uint64_t){return cached;};
    int32_t offset=0;
#include "tile_gate.inc"
    return true;
}
static bool fits(const band_plan::Visit& plan,uint64_t center,bool fast){
    const struct {uint64_t center;} cache_{center};
    const unsigned source=13,rate=plan.rate,width=plan.width;
    const int shift=plan.bins;
    int32_t offset_hz=0;
#include "tile_geometry.inc"
    return geometry;
}
static void sweeps(){
    namespace bp=band_plan;
    constexpr uint64_t lo=6900000000ULL,hi=7000000000ULL;
    unsigned captures=0,visits=0;
    for(unsigned mask=1;mask<64;mask++){
        uint64_t cursor[6]={};
        for(unsigned tile=0;tile<7;++tile){
            for(unsigned i=0;i<2048;++i)
                x[i]=IQ8{int8_t((i%4==0)?40:1),int8_t(tile)};
            Group g;
            for(unsigned j=0;j<6;++j)if(mask&(1u<<j)){
                const auto s=bp::slice(lo,hi,cursor[j],{0,0,0});
                auto p=bp::plan_visit(s,{0,0,0},false);
                assert(p.width==(tile<5?15000000u:12500000u));
                const auto c=p.center;
                assert(gate(p,c,false)&&fits(p,c,false));
                assert(!gate(p,c+1,false)&&!fits(p,c+1,false));
                assert(!gate(p,c,false,true)&&!gate(p,c,false,false,false)&&!gate(p,c,false,false,true,false));
                assert(g.visit(j,g.calls?13:0,p.rate,p.width,0,0,3,true,1,c));
                Block ref{};d::Workspace clean{};diag::Stats raw{};uint32_t rails=0;
                assert(d::measure(clean,read_iq,p.width,ref,0,&rails,p.rate,&raw,d::can_decimate(p.width,p.rate,0)));
                assert(!std::memcmp(&ref,&g.result,sizeof ref));
                p.rf.average=1;
                assert(!gate(p,c,false));
                cursor[j]=bp::advance(s,hi);
                assert((cursor[j]==0)==(tile==6));
                ++visits;g.now_us+=100;
            }
            assert(g.calls==1&&g.cache_.group.seen==mask);
            ++captures;
        }
    }
    assert(captures==441&&visits==1344);
    auto tail=bp::plan_visit({lo,lo+8000000},{0,0,0},false);
    assert(!gate(tail,tail.center+1,false)&&!fits(tail,tail.center+1,false));
    assert(gate(tail,tail.center+1,true)&&fits(tail,tail.center+1,true));
    for(unsigned mode:{1,3,4,5}){
        Group g;
        assert(g.visit(0,0,20000000,15000000));
        assert(!g.visit(1,13,20000000,15000000,0,0,mode,true,mode==3?2:1));
    }
    std::fprintf(stderr,"D28_TILE_PASS masks=63 visits=%u groups=%u six=7/42\n",visits,captures);
}
static void pulses(){
    unsigned groups=0,active=0;
    // Move a 2048-IQ window across 1, 2, 5 and 10 ms rectangular gates
    // through the interior. No model of the hardware revisit interval.
    for(auto rate:{5000000u,10000000u,20000000u})
    for(auto width:{rate/64,rate/5,rate/2,12500000u,15000000u})
    for(int ms:{10,5,2,1}){
    if(width>rate/2&&rate!=20000000u)continue;
    const int length=int(rate/1000)*ms;
    for(int pos:{-2048,-1024,0,length/10,length/2,length*9/10,
                 length-1024,length,length+2048}){
        for(int i=0;i<2048;++i){
            const int t=i+pos;
            const double phase=6.283185307179586*(t%256)/256.;
            x[i]=t>=0&&t<length?
                IQ8{int8_t(44*std::cos(phase)),int8_t(44*std::sin(phase))}:IQ8{1,2};
        }
        Group g;
        assert(g.visit(0,0,rate,width));
        if(pos>=0&&pos+2048<=length)++active;
        if(pos+2048<=0||pos>=length)assert(g.result.peak_power<50u*65536u);
        else assert(g.result.peak_power>1000u*65536u);
        for(unsigned j=1;j<6;++j){
            g.now_us+=100;
            assert(g.visit(j,13,rate,width));
            d::Workspace clean{};Block ref{};diag::Stats raw{};uint32_t rails=0;
            assert(d::measure(clean,read_iq,width,ref,0,&rails,rate,&raw,d::can_decimate(width,rate,0)));
            static_assert(sizeof(Block)==32);
            assert(!std::memcmp(&ref,&g.result,sizeof ref));
            const auto& q=g.last_diag_;
            assert(q.sum_i==raw.sum_i&&q.sum_q==raw.sum_q&&q.sum_power==raw.sum_power);
            assert(q.peak_power==raw.peak_power&&q.rate==raw.rate&&!q.rails);
        }
        assert(g.calls==1&&g.cache_.group.seen==63);
        assert(!g.visit(1,13,rate,width));
        ++groups;
    }
    }
    assert(groups==324+72);
    constexpr unsigned r=20000000,w=2000000;
    Group g;
    assert(g.visit(0,0,r,w));
    assert(g.visit(1,13,r,w/2)&&g.calls==2);
    assert(g.visit(2,13,r,w,0,100000)&&g.calls==3);
    assert(g.visit(3,13,r,w)&&g.calls==3);
    assert(g.visit(0,0,r,w,256)&&g.visit(1,13,r,w,256)&&g.calls==4);
    assert(g.visit(2,13,r,w,-256)&&g.calls==5);
    for(unsigned fault=0;fault<9;++fault){
        Group a;assert(a.visit(0,0,r,w));
        a.now_us=fault==0?21001:1100;
        a.step=fault==1?20000:0;
        neptun_rx::ownership_fault=fault==2;
        gpio.CTRL_ENABLE=fault==3;
        assert(!a.visit(1,fault==4?14:13,fault==5?r/2:r,w,fault==6?256:0,0,fault==7?1:3,fault!=8));
        assert(!a.cache_.group.source);
    }
    x[4].i=127;
    assert(!g.visit(0,0,r,w)&&!g.cache_.group.source&&!g.visit(1,13,r,w));
    std::fprintf(stderr,"D20_WINDOW_PASS ms=10,5,2,1 groups=%u full=%u channels=6 filters=1/6 wide=72\n",groups,active);
}
}
#endif
int main(){
#if defined(NEPTUN_D18_PROBE)
    probe::pulses();
    probe::sweeps();
#endif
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
