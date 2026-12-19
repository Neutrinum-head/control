// SPDX-License-Identifier: GPL-2.0-or-later
#include "benchmark.hpp"
#include <array>
#include <cstdlib>
#include <iostream>
namespace ni=neptun_indicator;
namespace bm=ni::bounded;
namespace bn=ni::benchmark;
static unsigned checks=0;
static void check(bool ok,const char* message){
    ++checks;if(!ok){std::cerr<<"FAIL "<<message<<" "<<checks<<"\n";std::exit(1);}
}
struct Clock {
    uint32_t now{},step{1};
    uint32_t operator()(){const uint32_t t=now;now+=step;return t;}
};
struct Order {
    unsigned used{};
    char entries[16]{};
    void add(char c){if(used<16)entries[used++]=c;}
};
template<bm::Path path> struct Collector {
    Clock& clock;Order& order;uint32_t duration;
    bool fail{},wrong{},wrong_later{};
    unsigned calls{};
    bool operator()(const ni::IQ8* src,size_t n,bm::Block& out){
        order.add(path==bm::Path::Integer?'I':'F');
        ++calls;
        clock.now+=duration;
        if(fail)return false;
        if(!bm::collect<path>(src,n,out))return false;
        if(wrong||(wrong_later&&calls>1))out.rail_count=out.rail_count?0:1;
        return true;
    }
};
static void protocol(){
    std::array<ni::IQ8,2> a{{{3,4},{0,0}}};
    Clock c{UINT32_MAX-3,1};Order o{};
    Collector<bm::Path::Integer> i{c,o,10};
    Collector<bm::Path::FloatCorrected> f{c,o,20};
    bn::Result r{};
    check(bn::run(a.data(),a.size(),4,100,c,i,f,r)==bn::Status::Ok,"wrap and success");
    check(r.samples==2&&r.pairs==4,"metadata");
    check(r.integer.count==4&&r.integer.total==44&&r.integer.minimum==11&&r.integer.maximum==11,"integer summary");
    check(r.fpu.count==4&&r.fpu.total==84&&r.fpu.minimum==21&&r.fpu.maximum==21,"fpu summary");
    check(r.counter_read.count==4&&r.counter_read.total==4&&r.counter_read.minimum==1&&r.counter_read.maximum==1,"overhead separate");
    const char expected[]="IFIFFIIFFI";
    check(o.used==10,"warmup and pairs");
    for(unsigned k=0;k<o.used;++k)check(o.entries[k]==expected[k],"order");
    const auto saved=r;
    for(uint32_t pairs:{0u,1u,3u,1025u,1026u}){
        check(bn::run(a.data(),a.size(),pairs,100,c,i,f,r)==bn::Status::Invalid,"invalid pairs");
    }
    check(bn::run(nullptr,2,2,100,c,i,f,r)==bn::Status::Invalid,"null");
    check(bn::run(a.data(),0,2,100,c,i,f,r)==bn::Status::Invalid,"empty");
    check(bn::run(a.data(),bm::max_count+1u,2,100,c,i,f,r)==bn::Status::Invalid,"count");
    check(bn::run(a.data(),2,2,0,c,i,f,r)==bn::Status::Invalid,"limit zero");
    check(bn::run(a.data(),2,2,UINT32_MAX,c,i,f,r)==bn::Status::Invalid,"limit range");
    c.step=0;check(bn::run(a.data(),2,2,100,c,i,f,r)==bn::Status::CounterFault,"stalled");
    c.step=1;check(bn::run(a.data(),2,2,10,c,i,f,r)==bn::Status::CounterFault,"over limit");
    i.fail=true;check(bn::run(a.data(),2,2,100,c,i,f,r)==bn::Status::CollectorFault,"collector failure");i.fail=false;
    f.wrong=true;check(bn::run(a.data(),2,2,100,c,i,f,r)==bn::Status::Mismatch,"warmup mismatch");f.wrong=false;
    f.calls=0;f.wrong_later=true;check(bn::run(a.data(),2,2,100,c,i,f,r)==bn::Status::Mismatch,"later mismatch");
    check(r.samples==saved.samples&&r.pairs==saved.pairs&&r.integer.total==saved.integer.total&&r.fpu.total==saved.fpu.total&&r.counter_read.total==saved.counter_read.total,"atomic on failure");
    bn::Summary s{};s.add(9);s.add(3);s.add(20);
    check(s.count==3&&s.minimum==3&&s.maximum==20&&s.total==32,"variable summary");
}
static void laboratory(){
    std::array<ni::IQ8,2048> a{};
    for(size_t k=0;k<a.size();++k)a[k]={int8_t(int(k%127)-63),int8_t(int(k%61)-30)};
    Clock c{};Order o{};
    Collector<bm::Path::Integer> i{c,o,10};
    Collector<bm::Path::FloatCorrected> f{c,o,20};
    bn::Result r{};
    check(bn::run(a.data(),a.size(),16,100,c,i,f,r)==bn::Status::Ok,"varying synthetic block");
    check(r.samples==2048&&r.integer.count==16&&r.fpu.count==16,"block counters");
    a.fill({64,0});
    check(bn::run(a.data(),a.size(),2,100,c,i,f,r)==bn::Status::Ok,"constant synthetic block");
}
int main(){protocol();laboratory();std::cout<<"NEPTUN_A08_3C_BENCH_HOST_PASS checks="<<checks<<" FAKE_CLOCK_ONLY\n";}
