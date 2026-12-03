// SPDX-License-Identifier: GPL-2.0-or-later
#include "measurement_core.hpp"
#include "../p07a/spectrum_frame.hpp"
#include "../a04_f6/windowed_spectrum.hpp"
#include "../a04_f6_f2/channel_config.hpp"
#include <cassert>
#include <cstdio>
namespace {
using neptun_dsp::Block;
using neptun_dsp::Power;
static Block a,b;
static Power pa,pb;
static neptun_dsp::Complex input[2048];
// Both actual old implementations are given the same natural-order transform.
// The actual ARM native FFT is not executed here.
void transform(Block& x){
    Block normal{};
    for(unsigned i=0;i<256;++i)normal[i]=x[neptun_dsp::reverse8(i)];
    assert(neptun_measure_core::fft(normal.data(),256));x=normal;
}
}
int main(){
    unsigned checks=0;
    for(int k=-126;k<=126;++k){
        for(double fraction: {0.0,0.37}){
            for(unsigned i=0;i<2048;++i){
                const double phase=2*neptun_measure_core::pi*(k+fraction)*i/256.0;
                // Same C8 quantization and normalization as physical path.
                input[i]=neptun_dsp::Complex(
                    float(int(std::round(63*std::cos(phase))))/128,
                    float(int(std::round(63*std::sin(phase))))/128);
            }
            neptun_dsp::spectrum(a,pa,[](unsigned i){return input[1792+i];},transform);
            neptun_window::measure(b,pb,1,false,[](unsigned,unsigned i){return input[1792+i];},transform);
            uint8_t ba[128]{},bb[128]{};
            neptun_dsp::reduce(pa,ba);neptun_dsp::reduce(pb,bb);
            for(unsigned i=0;i<256;++i){assert(pa[i]==pb[i]);++checks;}
            for(unsigned i=0;i<128;++i){assert(ba[i]==bb[i]);++checks;}
        }
    }
    neptun_config::Channel c{};
    for(unsigned i=0;i<128;++i){
        const auto f5=(89000000u+156250u*i+39062u+50000u)/100000u;
        assert(f5==neptun_config::peak_tenth_mhz(c,i));++checks;
    }
    std::printf("F5/F6 RECT AVG1 actual source regression HOST PASS: %u checks\n",checks);
}
