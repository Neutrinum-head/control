// SPDX-License-Identifier: GPL-2.0-or-later
#include "spectral_reference.hpp"
#include <cassert>
#include <cstdio>
#include <cmath>
namespace sr=neptun_indicator::spectral_reference;
namespace ro=neptun_indicator::rf_observation;
namespace an=neptun_indicator::adaptive_noise;
static bool convert(float p,int16_t& out){
    if(!(p>0)||!std::isfinite(p))return false;
    const double db=100*std::log10(double(p));
    if(db<-2000||db>100)return false;
    out=int16_t(std::round(db));return true;
}
static void transform(neptun_dsp::Block& x){
    neptun_dsp::Block y{};
    for(unsigned k=0;k<256;++k)for(unsigned n=0;n<256;++n){
        const double a=-6.283185307179586*k*n/256.0;
        y[k]+=x[neptun_dsp::reverse8(n)]*neptun_dsp::Complex(float(std::cos(a)),float(std::sin(a)));
    }
    x=y;
}
int main(){
    sr::Selection s{};
    assert(sr::select(20000000,10000000,-1000000,1000000,s));
    assert(s.lm==255&&s.rm==255);
    for(unsigned i=0;i<8;++i){
        assert((int(s.left[i])-128)*20000000LL<=-1000000LL*256-60000000);
        assert((int(s.right[i])-128)*20000000LL>=1000000LL*256+60000000);
        if(i){assert(s.left[i]<s.left[i-1]);assert(s.right[i]>s.right[i-1]);}
    }
    neptun_dsp::Power p{};
    p.fill(1.5f*20000000/256*1e-10f);
    p[s.left[0]]*=1000;p[s.right[0]]*=1000;
    auto floor=sr::density(p,s,20000000,true,convert);
    assert(floor.status==an::Status::Ready&&floor.density==-1000);
    for(unsigned i=0;i<8;++i)p[s.right[i]]*=100;
    assert(sr::density(p,s,20000000,true,convert).status==an::Status::Disagreement);
    assert(sr::density(p,s,20000000,false,convert).status==an::Status::Invalid);
    assert(!sr::select(20000000,10000000,-4900000,4900000,s));
    assert(sr::select(20000000,10000000,-1000000,1000000,s));
    // Actual existing Hann transform on deterministic complex white noise.
    // One strong in-channel CW plus an adjacent isolated tone. The model
    // only checks density within statistical tolerance; not RF accuracy.
    neptun_dsp::Block work{};
    uint32_t rng=1234567;unsigned reads=0;
    auto sample=[&](unsigned n){
        ++reads;
        auto uniform=[&](){rng=1664525u*rng+1013904223u;return float(rng>>16)/65536.0f-0.5f;};
        const double a=6.283185307179586*16*n/256.0;
        return neptun_dsp::Complex(0.03f*uniform(),0.03f*uniform())+
            neptun_dsp::Complex(0.1f,0)+neptun_dsp::Complex(0.02f*float(std::cos(a)),0.02f*float(std::sin(a)));
    };
    const auto measured=sr::measure(work,p,s,20000000,true,sample,transform,convert);
    assert(reads==2048&&measured.status==an::Status::Ready);
    const double expected=100*std::log10(2*0.03*0.03/12/20000000);
    assert(std::abs(measured.density-expected)<35);
    ro::Context ctx{100000000,20000000,2000000,1,633,16,16,0,0};
    ro::Observation a{ctx,1,1,0,true},b=a;
    ro::Calibration cal{ctx,-1000,true,true};
    assert(ro::matches(cal,a));
    int16_t delta=0;
    assert(ro::relative(a,b,floor,-267,delta)&&delta==100);
    b.sequence++;assert(!ro::relative(a,b,floor,-267,delta));
    b.context.lna=8;assert(!ro::matches(cal,b));
    ro::GainTransfer g{ctx,b.context,-80,true};
    assert(ro::apply(g,a,b,-347,delta)&&delta==-267);
    b.rails=1;assert(!ro::apply(g,a,b,-347,delta));
    b.rails=0;b.context.response_id=2;assert(!ro::apply(g,a,b,-347,delta));
    // Independent libm reference; do not substitute the candidate into
    // the original transform test until the result is checked.
    unsigned cases=0,logs=0;
    double max_db10=0,max_relative=0;
    auto compare=[&](float x){
        int16_t a=12345,b=12345;
        const bool ref=convert(x,a),got=sr::convert_power(x,b);
        assert(ref==got&&(!ref||a==b));
        float approx;
        if(neptun_indicator::compact_math::fp32::power_db10(x,approx)){
            const double error=std::abs(double(approx)-100*std::log10(double(x)));
            max_db10=std::max(max_db10,error);
            // Across the entire normal binary32 domain, not only RF range.
            assert(error<0.002);++logs;
        }
        ++cases;
    };
    for(int k=-2001;k<=101;++k){
        for(double boundary:{double(k),double(k)+0.5}){
            const float center=float(std::pow(10.0,boundary/100));
            float lo=center,hi=center;
            compare(center);
            for(unsigned i=0;i<32;++i){
                lo=std::nextafter(lo,0.0f);
                hi=std::nextafter(hi,std::numeric_limits<float>::infinity());
                compare(lo);compare(hi);
            }
        }
    }
    uint32_t random=0x12345678u;
    for(unsigned i=0;i<262144;++i){
        random^=random<<13;random^=random>>17;random^=random<<5;
        compare(neptun_indicator::compact_math::fp32::number(random));
    }
    for(float x:{0.0f,-0.0f,1.0f,10.0f,std::numeric_limits<float>::denorm_min(),
                 std::numeric_limits<float>::min(),std::numeric_limits<float>::max(),
                 std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()})compare(x);
    for(unsigned i=0;i<=131072;++i){
        const float x=-16.0f*float(i)/131072;
        float y;
        assert(neptun_indicator::compact_math::fp32::release_exp(x,y));
        const double reference=std::exp(double(x));
        const double relative=std::abs(double(y)/reference-1.0);
        max_relative=std::max(max_relative,relative);
        assert(relative<2e-6);
    }
    float ignored;
    assert(!neptun_indicator::compact_math::fp32::release_exp(-17,ignored));
    assert(!neptun_indicator::compact_math::fp32::release_exp(1,ignored));
    assert(!neptun_indicator::compact_math::fp32::release_exp(std::numeric_limits<float>::quiet_NaN(),ignored));
    auto candidate=sr::density(p,s,20000000,true,sr::convert_power);
    auto reference=sr::density(p,s,20000000,true,convert);
    assert(candidate.status==reference.status&&candidate.density==reference.density);
    std::printf("A09_FP32_SPECTRAL_LOG_EXP_HOST_PASS cells=%u log=%u max_db10=%.9g exp=131073 max_relative=%.9g\n",cases,logs,max_db10,max_relative);
    std::printf("A09_SHARED_RF_REFERENCE_HOST_PASS reads=%u density=%d expected=%.1f\n",reads,measured.density,expected);
}
