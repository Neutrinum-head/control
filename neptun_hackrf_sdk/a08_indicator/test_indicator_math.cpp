// SPDX-License-Identifier: GPL-2.0-or-later
#include "indicator_math.hpp"
#include <array>
#include <cstdlib>
#include <iostream>
using namespace neptun_indicator;
static unsigned checks=0;
static void check(bool b,const char* label) {
    ++checks;
    if (!b) {std::cerr<<"FAIL: "<<label<<" check "<<checks<<"\n";std::exit(1);}
}
static bool near(double a,double b,double e=1e-8){return std::abs(a-b)<=e;}
template<size_t N> static Block block(const std::array<IQ8,N>& a,double seconds=0.01,uint64_t gen=1,bool contiguous=true){
    Block b{};check(accumulate(a.data(),a.size(),b.moments),"accumulate");b.seconds=seconds;b.generation=gen;b.contiguous=contiguous;return b;
}
static void numerical(){
    check(power({-128,-128})==32768,"negative rail");
    check(power({127,127})==32258,"positive rail");
    for(int i=-128;i<=127;++i)for(int q=-128;q<=127;++q)
        check(power({int8_t(i),int8_t(q)})==uint32_t(i*i+q*q),"all C8 pairs");
    const std::array<IQ8,4> a{{{3,4},{-3,-4},{0,0},{-128,-128}}};
    auto b=block(a);Stats s{};
    check(stats(b.moments,s),"stats");check(near(s.mean_power,8204.5),"mean");
    check(near(s.rms,std::sqrt(8204.5)),"rms");check(s.rail_hit&&s.peak_power==32768,"rail");
    Moments left{},right{},merged{};
    check(accumulate(a.data(),2,left)&&accumulate(a.data()+2,2,right)&&merge(left,right,merged),"merge");
    check(merged.sum_power==b.moments.sum_power&&merged.count==4&&near(merged.sum_envelope,b.moments.sum_envelope),"merge exact");
    const uint64_t n=200000;
    Moments large{n,n*32768,n,double(n)*std::sqrt(32768.0),32768};
    check(valid(large)&&large.sum_power>std::numeric_limits<uint32_t>::max(),"64 bit");
    auto old=merged;check(!accumulate(nullptr,2,merged)&&!accumulate(a.data(),0,merged)&&merged.sum_power==old.sum_power,"empty atomic");
    auto bad=large;bad.sum_power=bad.count*32768+1;check(!valid(bad),"invalid sum");
    bad=large;bad.sum_envelope=std::numeric_limits<double>::quiet_NaN();check(!valid(bad),"nan");
    const uint64_t maxn=std::numeric_limits<uint64_t>::max()/32768;
    Moments bound{maxn,0,0,0,0};
    Moments one{1,0,0,0,0};
    check(valid(bound)&&!merge(bound,one,merged),"overflow merge");
    check(dbfs(16384).valid&&near(dbfs(16384).db,0),"normalization");
    check(near(dbfs(32768).db,3.010299956639812),"corner");
    check(near(dbfs(4096).db,-6.020599913279624),"half amplitude");
    check(dbfs(0).valid&&std::isinf(dbfs(0).db)&&dbfs(0).db<0&&!dbfs(-1).valid,"zero invalid");
}
static void signals(){
    std::array<IQ8,256> cw{},am{},pulse{},noise{},zero{};
    const IQ8 phases[4]={{64,0},{0,64},{-64,0},{0,-64}};
    uint32_t seed=123456789;
    for(size_t k=0;k<cw.size();++k){
        cw[k]=phases[k%4];const int a=(k/16)%2?24:72;
        am[k]={int8_t(int(cw[k].i)*a/64),int8_t(int(cw[k].q)*a/64)};
        pulse[k]=k%64<8?cw[k]:IQ8{};
        seed=seed*1664525u+1013904223u;const int i=int((seed>>24)&31)-16;
        seed=seed*1664525u+1013904223u;const int q=int((seed>>24)&31)-16;
        noise[k]={int8_t(i),int8_t(q)};
    }
    Meter meter;Config cfg{};
    auto c=block(cw),a=block(am),p=block(pulse),n=block(noise),z=block(zero);
    check(meter.accept(c,cfg)&&near(meter.value().avg_power,4096)&&near(meter.value().act_amplitude,0),"CW");
    meter.reset();check(meter.accept(a,cfg)&&near(meter.value().act_amplitude,24),"AM envelope SD");
    meter.reset();check(meter.accept(p,cfg)&&near(meter.value().avg_power,512)&&near(meter.value().act_amplitude,std::sqrt(448.0)),"pulse");
    meter.reset();check(meter.accept(n,cfg)&&meter.value().act_amplitude>0&&!meter.value().rail_hit,"noise nonzero not classification");
    meter.reset();check(meter.accept(z,cfg)&&meter.value().avg_dbfs.valid&&std::isinf(meter.value().avg_dbfs.db),"zero");
    check(meter.accept(c,cfg)&&meter.value().continuous&&meter.value().act_amplitude>0,"block change");
    const double prev=meter.value().avg_power;auto invalid=c;invalid.seconds=-1;
    check(!meter.accept(invalid,cfg)&&meter.value().avg_power==prev,"invalid no mutation");
    meter.missing();check(!meter.value().valid&&!meter.value().avg_dbfs.valid&&!meter.value().act_dbfs.valid,"missing");
    check(meter.accept(c,cfg)&&!meter.value().continuous&&near(meter.value().act_amplitude,0),"gap no invented activity");
    a.generation=2;check(meter.accept(a,cfg)&&!meter.value().continuous&&near(meter.value().act_amplitude,24),"generation");
    c.generation=2;c.contiguous=false;check(meter.accept(c,cfg)&&!meter.value().continuous&&near(meter.value().act_amplitude,0),"explicit gap");
    check(near(follow(0,100,0.15,cfg.avg),100*(1-std::exp(-1.0))),"attack");
    check(near(follow(100,0,0.4,cfg.avg),100*std::exp(-1.0)),"release");
    double v=0;for(int k=0;k<15;++k)v=follow(v,100,0.01,cfg.avg);
    check(near(v,follow(0,100,0.15,cfg.avg)),"time partition");
    std::cout<<"CW 4096/ACT 0; AM SD 24; pulse power 512/SD "<<std::sqrt(448.0)<<"\n";
}
static void reference_display(){
    const std::array<IQ8,2> lo{{{16,0},{0,16}}},hi{{{32,0},{0,32}}},rail{{{-128,0},{0,-128}}},zero{};
    auto l=block(lo),h=block(hi),r=block(rail),z=block(zero);
    Reference ref;
    check(!ref.freeze()&&!ref.learn(r),"empty or rail ref");
    check(ref.learn(l)&&ref.samples()==2&&near(ref.mean_power(),256),"learn");
    check(near(relative(dbfs(1024),ref,1,false).db,6.020599913279624),"relative manual bg");
    check(!relative(dbfs(1024),ref,1,true).valid,"unfrozen");
    check(ref.freeze()&&!ref.learn(h)&&ref.mean_power()==256,"freeze");
    check(!relative(dbfs(1024),ref,2,true).valid,"reference generation");
    auto d=relative(dbfs(1024),ref,1,true);check(d.valid&&compare(d,6,1,false).outside,"reference threshold");
    check(compare({true,5.5},6,1,true).outside&&!compare({true,5.5},6,1,false).outside,"threshold hysteresis");
    check(!compare({true,5},6,1,true).outside&&compare({true,-7},6,1,false).outside,"threshold release");
    ref.reset();check(ref.learn(z)&&!ref.freeze(),"zero ref");
    ref.reset();check(ref.learn(l)&&ref.learn(h)&&near(ref.mean_power(),640),"weighted reference");
    auto other=h;other.generation=2;check(!ref.learn(other)&&ref.samples()==4,"reject mixed reference");
    Scale s{-60,1,0.5,60};Bar b{};
    check(led({true,-60},s).lit==0&&led({true,0},s).lit==60,"endpoints");
    check(led(dbfs(0),s).valid&&led(dbfs(0),s).lit==0,"zero display");
    b=led({true,-50},s);check(b.lit==10,"initial");
    b=led({true,-49.4},s,b);check(b.lit==10,"up deadband");
    b=led({true,-49.2},s,b);check(b.lit==11,"up");
    b=led({true,-49.6},s,b);check(b.lit==11,"down deadband");
    b=led({true,-49.8},s,b);check(b.lit==10,"down");
    for(double step:{0.5,1.0,1.5,2.0}){
        Scale q{-60*step,step,0.5,60};Bar x{};
        for(int k=0;k<=600;++k){auto y=led({true,q.low+step*k/10.0},q,x);check(y.valid&&y.lit>=x.lit&&y.lit<=60,"monotonic LED");x=y;}
        check(x.lit==60,"full bar");
    }
    check(!led({},s).valid&&!led({true,-10},{0,0,0,60}).valid,"invalid bar");
    ToneConfig t{-60,0,300,2500,-60};double f=0;
    for(int i=-60;i<=0;++i){auto x=tone({true,double(i)},t);check(x.audible&&x.hz>=f,"tone monotonic");f=x.hz;}
    check(near(tone({true,-60},t).hz,300)&&near(f,2500),"tone endpoints");
    check(near(tone({true,-30},t).hz,std::sqrt(300*2500.0)),"geometric midpoint");
    check(!tone({},t).audible&&!tone(dbfs(0),t).audible&&!tone({true,-61},t).audible,"mute");
}
int main(){numerical();signals();reference_display();std::cout<<"NEPTUN_A08_MATH_HOST_PASS checks="<<checks<<"\n";}
