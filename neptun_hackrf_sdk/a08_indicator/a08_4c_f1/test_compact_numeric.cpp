// SPDX-License-Identifier: GPL-2.0-or-later
#include "compact_numeric.hpp"
#include <cstdlib>
#include <iostream>
#include <string>
#include <algorithm>
namespace n=neptun_indicator::numeric;
namespace p=neptun_indicator::presentation;
static unsigned checks=0;
static void check(bool ok,const char* name){++checks;if(!ok){std::cerr<<"FAIL "<<name<<" "<<checks<<"\n";std::exit(1);}}
int main(){
    for(int32_t i=INT16_MIN;i<=INT16_MAX;++i){
        const auto c=p::Db10(i);
        std::string expected;
        if(c==p::unavailable)expected="----";
        else if(c==p::zero_power)expected="ZERO";
        else if(c==p::below_range)expected="LOW";
        else if(c==p::above_range)expected="HIGH";
        else {const auto a=std::abs(i);expected=(i<0?"-":"")+std::to_string(a/10)+"."+std::to_string(a%10);}
        check(std::string(n::format(c).data)==expected,"all decimal codes");
    }
    n::AudioOptions a{};
    check(n::audio_options(300,2500,50,true,a)&&a.min_hz==300&&a.max_hz==2500&&a.volume_percent==50&&a.enabled,"audio config");
    check(!n::audio_options(0,2500,50,true,a)&&a.min_hz==300,"zero frequency");
    check(!n::audio_options(300,65536,50,true,a)&&a.max_hz==2500,"frequency overflow");
    check(!n::audio_options(300,200,50,true,a),"inverted");
    check(!n::audio_options(300,2500,101,true,a)&&a.volume_percent==50,"volume");
    check(n::audio_options(1,65535,0,false,a)&&a.max_hz==65535&&!a.enabled,"representation ends");
    check(!n::ratio_db(-1,1).valid&&!n::ratio_db(1,0).valid,"invalid ratio");
    check(n::decimal(n::ratio_db(0,1))==p::zero_power,"zero ratio");
    check(!n::interpolate(1,2,1,0).valid&&!n::interpolate(1,2,-1,1).valid,"invalid response");
    double max_db=0,max_relative=0,max_quant=0;
    for(int i=-30;i<=30;++i){
        const float value=std::pow(10.0f,float(i)/3.0f);
        for(int j=-30;j<=30;++j){
            const float ref=std::pow(10.0f,float(j)/3.0f);
            const auto z=n::ratio_db(value,ref);
            const double expected=10.0*(std::log10(double(value))-std::log10(double(ref)));
            const double error=std::abs(double(z.value)-expected);
            max_db=std::max(max_db,error);check(z.valid&&error<0.0001,"float db");
            const auto q=n::decimal(z);
            max_quant=std::max(max_quant,std::abs(double(q)/10.0-expected));
            check(p::finite(q)&&std::abs(double(q)/10.0-expected)<=0.0501,"quantized float");
        }
    }
    for(int i=0;i<=64;++i)for(int j=0;j<=64;++j)for(float t:{0.0f,0.0001f,0.01f,0.1f,1.0f,10.0f,100.0f}){
        const float x=float(i*i),y=float(j*j);
        const auto z=n::interpolate(x,y,t,0.1f);
        const double alpha=-std::expm1(-double(t)/double(0.1f));
        const double ref=(1-alpha)*x+alpha*y;
        const double error=std::abs(double(z.value)-ref)/std::max(1.0,std::max(double(x),double(y)));
        max_relative=std::max(max_relative,error);
        check(z.valid&&error<0.000001,"float response");
    }
    check(n::decimal({true,-1e30f})==p::below_range&&n::decimal({true,1e30f})==p::above_range,"float extremes");
    check(n::decimal({true,std::numeric_limits<float>::quiet_NaN()})==p::unavailable,"float nan");
    std::cout<<"A08_4C_F1 HOST text="<<sizeof(n::Text)<<" audio="<<sizeof(n::AudioOptions)<<" max_db_error="<<max_db<<" max_quant_error="<<max_quant<<" max_scaled_response_error="<<max_relative<<"\n";
    std::cout<<"NEPTUN_A08_4C_F1_HOST_PASS checks="<<checks<<" SYNTHETIC_ONLY\n";
}
