#include "fast_numeric.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <random>
using namespace neptun_indicator::fast_numeric;
int main(){
    std::mt19937 rng(0x90f32u);
    double logerr=0,avgerr=0,acterr=0,pulseerr=0,experr=0,werr=0;unsigned ledmax=0,levelmax=0;
    unsigned long long samples=0,blocks=0,leds=0;
    auto check=[&](float a,double b){
        if(!std::isfinite(b)){assert(a==b);return;}
        assert(std::isfinite(a));
        for(float span:{1.0f,6.0f,12.0f,30.0f,60.0f}){
            const float low=-100.0f+float(rng()%1000)*0.1f;
            const auto x=led(a,low,60.0f/span,60);
            const auto y=unsigned(std::clamp((b-low)/(double(span)/60),0.0,60.0)+0.5);
            const unsigned d=x>y?x-y:y-x;ledmax=std::max(ledmax,d);assert(d<=1);++leds;
        }
        const unsigned d=unsigned(std::abs(std::lround(a*10.0f)-std::lround(b*10.0)));levelmax=std::max(levelmax,d);assert(d<=1);
    };
    for(uint32_t k=0;k<=1000000;++k){
        float x=1.0f+float(k)/1000000.0f;
        float p=std::ldexp(x,int(k%65)-40);
        double ref=10.0*std::log10(double(p)/16384.0);
        float val=dbfs(p);logerr=std::max(logerr,std::abs(val-ref));check(val,ref);
        float t=float(k)*0.00008f;
        experr=std::max(experr,std::abs(double(exp_neg(t))-std::exp(-double(t))));
        werr=std::max(werr,std::abs(double(weight(t))+std::expm1(-double(t))));
        ++samples;
    }
    for(unsigned k=0;k<50000;++k){
        uint32_t n=1+rng()%16384,base=rng()%46000,delta=rng()%342;
        uint32_t n1=rng()%n,n2=n-n1,e1=base,e2=base+delta;
        uint64_t s=uint64_t(n1)*e1+uint64_t(n2)*e2;
        uint64_t ss=uint64_t(n1)*e1*e1+uint64_t(n2)*e2*e2;
        uint64_t v=uint64_t(n)*ss-s*s;
        uint32_t peak=std::max(e1*e1,e2*e2);
        if(peak>0x80000000u)continue;
        float p=mean_power(ss,n),a=variance_power(v,n),pulse=pulse_excess(peak,n,uint32_t(s));
        double pd=double(ss)/(double(n)*65536),ad=double(v)/(double(n)*n*65536);
        double pulsed=std::max(0.0,std::sqrt(double(peak))/256.0-double(s)/(256.0*n));
        if(pd){avgerr=std::max(avgerr,std::abs(dbfs(p)-10*std::log10(pd/16384)));check(dbfs(p),10*std::log10(pd/16384));}else assert(p==0);
        if(ad){acterr=std::max(acterr,std::abs(dbfs(a)-10*std::log10(ad/16384)));check(dbfs(a),10*std::log10(ad/16384));}else assert(a==0);
        if(pulsed){pulseerr=std::max(pulseerr,std::abs(dbfs(pulse*pulse)-10*std::log10(pulsed*pulsed/16384)));assert(std::abs(dbfs(pulse*pulse)-10*std::log10(pulsed*pulsed/16384))<0.001);}else assert(pulse==0);
        ++blocks;
    }
    assert(logerr<0.001&&avgerr<0.001&&acterr<0.001&&experr<0.000002&&werr<0.000002);
    std::printf("FP32_HOST_PASS samples=%llu blocks=%llu led_checks=%llu max_led=%u max_db10=%u log_error=%.9g avg_error=%.9g act_error=%.9g pulse_error=%.9g exp_error=%.9g weight_error=%.9g\n",samples,blocks,leds,ledmax,levelmax,logerr,avgerr,acterr,pulseerr,experr,werr);
}
