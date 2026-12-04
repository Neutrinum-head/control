// SPDX-License-Identifier: GPL-2.0-or-later
#include "native_samples.hpp"
#include <array>
#include <complex>
#include <cstdlib>
#include <iostream>
namespace ni=neptun_indicator;
namespace bm=ni::bounded;
static unsigned checks=0;
static void check(bool ok,const char* name){++checks;if(!ok){std::cerr<<"FAIL "<<name<<" "<<checks<<"\n";std::exit(1);}}
static bool equal(const bm::Block& a,const bm::Block& b){
    return a.count==b.count&&a.sum_power==b.sum_power&&a.sum_q4==b.sum_q4&&
        a.sum_q4_squared==b.sum_q4_squared&&a.rail_count==b.rail_count&&a.peak_power==b.peak_power;
}
template<bm::Path path> static void compare(){
    std::array<std::complex<int8_t>,2048> native{};
    std::array<ni::IQ8,2048> reference{};
    for(unsigned pattern=0;pattern<3;++pattern){
        for(size_t i=0;i<native.size();++i){
            const int8_t a=pattern==0?64:pattern==1?int8_t(int(i%255)-127):int8_t(-128);
            const int8_t b=pattern==0?0:pattern==1?int8_t(int(i%199)-99):int8_t(127);
            native[i]={a,b};reference[i]={a,b};
        }
        for(size_t count:{size_t(1),size_t(511),size_t(512),size_t(513),native.size()}){
            bm::Block a{},b{};
            check(bm::collect<path>(reference.data(),count,a),"reference");
            check(ni::native_input::collect_native<path>(native.data(),count,b)&&equal(a,b),"typed equivalence");
            const auto saved=b;
            check(!ni::native_input::collect_native<path>(native.data(),0,b)&&equal(saved,b),"zero rejected");
            check(!ni::native_input::collect_native<path>(native.data(),bm::max_count+1u,b)&&equal(saved,b),"oversized rejected");
            check(!ni::native_input::collect_native<path>(static_cast<const std::complex<int8_t>*>(nullptr),count,b)&&equal(saved,b),"null rejected");
        }
    }
}
int main(){compare<bm::Path::Integer>();compare<bm::Path::FloatCorrected>();std::cout<<"NEPTUN_A08_LIVE_TYPED_HOST_PASS checks="<<checks<<" NO_HARDWARE\n";}
