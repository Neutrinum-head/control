// SPDX-License-Identifier: GPL-2.0-or-later
#include "block_moments.hpp"
#include <array>
#include <cstdlib>
#include <iostream>
namespace ni=neptun_indicator;
namespace bm=neptun_indicator::bounded;
static unsigned checks=0;
static double max_sample_error=0,max_mean_error=0,max_sd_error=0;
static void check(bool ok,const char* msg){
    ++checks;
    if(!ok){std::cerr<<"FAIL "<<msg<<" check="<<checks<<"\n";std::exit(1);}
}
static bool equal(const bm::Block& a,const bm::Block& b){
    return a.count==b.count&&a.sum_power==b.sum_power&&a.sum_q4==b.sum_q4&&
        a.sum_q4_squared==b.sum_q4_squared&&a.rail_count==b.rail_count&&a.peak_power==b.peak_power;
}
static void compare(const ni::IQ8* src,size_t n){
    ni::Moments ref{};ni::Stats s{};
    check(ni::accumulate(src,n,ref)&&ni::stats(ref,s),"reference");
    bm::Block a{},b{};
    check(bm::collect<bm::Path::Integer>(src,n,a)&&bm::collect<bm::Path::FloatCorrected>(src,n,b),"collect");
    check(equal(a,b),"two candidates");
    check(a.count==ref.count&&a.sum_power==ref.sum_power&&a.rail_count==ref.rail_count&&a.peak_power==ref.peak_power,"exact power moments");
    uint64_t v=0;check(bm::variance_numerator(a,v),"variance");
    const double mean=double(a.sum_q4)/(16.0*n),sd=std::sqrt(double(v))/(16.0*n);
    const double em=std::abs(mean-s.envelope_mean),es=std::abs(sd-s.envelope_sd);
    max_mean_error=std::max(max_mean_error,em);max_sd_error=std::max(max_sd_error,es);
    check(em<=1.0/32+1e-9&&es<=1.0/32+1e-6,"mean and SD quantization bound");
    if(n>1){
        bm::Block left{},right{},merged{};
        check(bm::collect<bm::Path::Integer>(src,n/2,left)&&
            bm::collect<bm::Path::FloatCorrected>(src+n/2,n-n/2,right)&&
            bm::merge(left,right,merged)&&equal(a,merged),"partition invariance");
    }
}
int main(){
    for(uint32_t p=0;p<=bm::max_power;++p){
        uint32_t i=0,f=0;check(bm::envelope_q4<bm::Path::Integer>(p,i)&&
            bm::envelope_q4<bm::Path::FloatCorrected>(p,f),"power domain");
        check(i==f&&i==uint32_t(std::floor(std::sqrt(double(p))*16+0.5)),"exact rounding");
        const double e=std::abs(double(i)/16-std::sqrt(double(p)));
        max_sample_error=std::max(max_sample_error,e);
        check(e<=1.0/32,"Q4 bound");
    }
    uint32_t sentinel=42;
    check(!bm::envelope_q4<bm::Path::Integer>(32769,sentinel)&&sentinel==42,"invalid power");
    for(int i=-128;i<=127;++i)for(int q=-128;q<=127;++q){
        const ni::IQ8 a[2]={{int8_t(i),int8_t(q)},{int8_t(i),int8_t(q)}};
        bm::Block b{};uint64_t v=1;
        check(bm::collect<bm::Path::Integer>(a,2,b)&&
            b.sum_power==2u*uint32_t(i*i+q*q)&&bm::variance_numerator(b,v)&&v==0,"all C8 constant envelope");
        check(b.rail_count==((i==-128||i==127||q==-128||q==127)?2u:0u),"rail");
    }
    std::array<ni::IQ8,2048> cw{},am{},pulse{},noise{};
    const ni::IQ8 phases[4]={{64,0},{0,64},{-64,0},{0,-64}};
    uint32_t seed=123456789;
    for(size_t k=0;k<cw.size();++k){
        cw[k]=phases[k%4];const int a=(k/16)%2?24:72;
        am[k]={int8_t(int(cw[k].i)*a/64),int8_t(int(cw[k].q)*a/64)};
        pulse[k]=k%64<8?cw[k]:ni::IQ8{};
        seed=seed*1664525u+1013904223u;const int i=int((seed>>24)&255)-128;
        seed=seed*1664525u+1013904223u;const int q=int((seed>>24)&255)-128;
        noise[k]={int8_t(i),int8_t(q)};
    }
    for(const auto* a:{&cw,&am,&pulse,&noise}){
        compare(a->data(),a->size());
        for(size_t n:{size_t(1),size_t(511),size_t(512),size_t(513),size_t(2047)})compare(a->data(),n);
    }
    std::array<ni::IQ8,bm::max_count> extreme{};
    extreme.fill({-128,-128});
    // Reference A08.2 computes variance from double moments; repeated
    // high constant envelope may suffer cancellation at this artificial
    // arithmetic boundary. Check exact integer expectations instead.
    bm::Block max{},tail{},out{};uint64_t v=1;
    check(bm::collect<bm::Path::Integer>(extreme.data(),extreme.size(),max)&&
          bm::collect<bm::Path::FloatCorrected>(extreme.data(),extreme.size(),out)&&equal(max,out),"max bound");
    check(max.sum_power==bm::max_count*32768u&&max.rail_count==bm::max_count&&
          bm::variance_numerator(max,v)&&v==0,"max exact");
    check(bm::collect<bm::Path::Integer>(extreme.data(),1,tail),"tail");
    const auto saved=out;
    check(!bm::merge(max,tail,out)&&equal(saved,out),"merge overflow atomic");
    check(!bm::collect<bm::Path::Integer>(extreme.data(),bm::max_count+1u,out)&&equal(saved,out),"count bound atomic");
    check(!bm::collect<bm::Path::Integer>(nullptr,1,out)&&!bm::collect<bm::Path::Integer>(extreme.data(),0,out)&&equal(saved,out),"null empty atomic");
    auto bad=max;bad.sum_q4_squared=0;check(!bm::valid(bad),"invalid variance");
    std::cout<<"A08_3 Q4 max sample error="<<max_sample_error<<" mean error="<<max_mean_error<<" SD error="<<max_sd_error<<"\n";
    std::cout<<"A08_3 host accumulator bytes="<<sizeof(bm::Block)<<" chunk="<<bm::chunk_count<<" max_count="<<bm::max_count<<"\n";
    std::cout<<"NEPTUN_A08_3_HOST_PASS checks="<<checks<<"\n";
}
