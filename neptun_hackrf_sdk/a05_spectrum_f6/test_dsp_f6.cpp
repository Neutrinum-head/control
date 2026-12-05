// SPDX-License-Identifier: GPL-2.0-or-later
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "config_wire.hpp"
#include "target_dsp.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_config_wire;
static neptun_target::Workspace ws{};
static neptun_dsp::Block work{};
static neptun_dsp::Power power{};
static uint8_t bins[2048]{};
static void transform(neptun_dsp::Block& x){
    neptun_dsp::Block y{};
    for(unsigned k=0;k<256;++k)y[k]=x[neptun_dsp::reverse8(k)];
    assert(neptun_measure_core::fft(y.data(),256));x=y;
}
int main(){
 unsigned checks=0;
 for(unsigned s=0;s<4;++s)for(unsigned w=0;w<3;++w)for(unsigned a=1;a<=8;a*=2){
    Request r{uint8_t(w),uint8_t(s),uint8_t(a),0};const unsigned n=size(r);
    unsigned captures=0;
    auto sample=[&](unsigned i){assert(i<2048);const double phase=2*neptun_measure_core::pi*19.0*i/n;
       return neptun_dsp::Complex(0.25f*float(std::cos(phase)),0.25f*float(std::sin(phase)));};
    assert(neptun_target::acquire(ws,work,power,bins,r,sample,transform,[&](){++captures;return true;}));
    assert(captures==(n*a>2048?a-1:0));assert(bins[n/2+19]==68&&bins[n/2-19]==0);++checks;
    if(n*a>2048){assert(!neptun_target::acquire(ws,work,power,bins,r,sample,transform,[](){return false;}));++checks;}
 }
 // Confirm power averaging, not coherent averaging of different phases.
 Request r{0,3,2,0};bool phase=false;
 assert(neptun_target::acquire(ws,work,power,bins,r,[&](unsigned i){
   const double x=2*neptun_measure_core::pi*19.0*i/2048;
   const float a=phase?-0.25f:0.25f;
   return neptun_dsp::Complex(a*float(std::cos(x)),a*float(std::sin(x)));
 },transform,[&](){phase=true;return true;}));
 assert(bins[1024+19]==68);
 std::printf("F6 POWER AVERAGING HOST PASS: %u checks\n",checks);
}
