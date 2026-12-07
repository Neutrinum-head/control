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
 uint8_t wire[512]{},copy[2048]{};
 for(unsigned shift=0;shift<4;++shift)for(unsigned delay=0;delay<3;++delay){
     Request q{0,uint8_t(shift),1,0,uint8_t(delay),true},received{};
     assert(publish(wire,42,q)&&read(wire,42,received)&&received.bulk&&received.settle==delay&&size(received)==size(q));
     for(unsigned i=0;i<size(q);++i)bins[i]=i%81;
     publish_bulk(wire,42,bulk_lo+4096,bins,size(q),123,7);
     Bulk v{};assert(read_bulk(wire,42,size(q),v)&&v.tick==123&&v.fft_ticks==7);
     assert(copy_bulk(wire,v,bins,copy));
     for(unsigned i=0;i<size(q);++i)assert(copy[i]==bins[i]);
     bins[0]^=1;assert(!copy_bulk(wire,v,bins,copy));bins[0]^=1;
     assert(!read_bulk(wire,43,size(q),v));
     assert(!bulk_address(bulk_hi-4,size(q))&&!bulk_address(bulk_lo-4,size(q))&&!bulk_address(bulk_lo+1,size(q)));
     auto bad=q;bad.settle=3;assert(!valid(bad));bad=q;bad.page=1;assert(!valid(bad));
 }
 std::printf("F6 POWER AVERAGING AND F4 BULK HOST PASS: %u DSP checks\n",checks);
}
