// SPDX-License-Identifier: GPL-2.0-or-later
#include "spectrum_frame.hpp"
#include "spectrum_wire.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace neptun_dsp;
static void reference(Block& work){
    Block result{};
    constexpr double pi=3.14159265358979323846;
    for(std::size_t k=0;k<bins;++k){std::complex<double> sum{};for(std::size_t n=0;n<bins;++n){const double phase=-2*pi*k*n/bins;const auto v=work[reverse8(n)];sum+=std::complex<double>(v.real(),v.imag())*std::complex<double>(std::cos(phase),std::sin(phase));}result[k]={static_cast<float>(sum.real()),static_cast<float>(sum.imag())};}
    work=result;
}
int main(){
    unsigned checks=0;Block work{};Power out{};
    neptun_spectrum::Frame f{},got{};uint8_t mem[512]{};
    assert(neptun_spectrum::empty(mem));++checks;
    assert(!neptun_spectrum::read(mem,got));++checks;
    for(unsigned mirror=0;mirror<2;++mirror){
        spectrum(work,out,[mirror](std::size_t n){auto v=synthetic(n);return mirror?Complex{v.real(),-v.imag()}:v;},reference);
        for(unsigned k=0;k<bins;++k){const float expected=k==192?(mirror?0.0625f:0.25f):k==64?(mirror?0.25f:0.0625f):0.0f;assert(std::abs(out[k]-expected)<1e-6f);++checks;}
        neptun_dsp::reduce(out,f.bars);
        for(unsigned k=0;k<128;++k){assert(f.bars[k]==(k==96?(mirror?68:74):k==32?(mirror?74:68):0));++checks;}
    }
    assert(quantize(0)==0&&quantize(1)==80&&quantize(0.01f)==60);++checks;
    std::memset(mem,0xA5,256);
    for(uint32_t seq=1;seq<=400;++seq){
        f.seq=seq;f.tick=seq*250;f.fft_ticks=1;
        neptun_spectrum::publish(mem,f);
        assert(neptun_spectrum::read(mem,got));++checks;
        assert(got.seq==seq&&got.tick==f.tick&&got.fft_ticks==1&&std::memcmp(f.bars,got.bars,128)==0);++checks;
        for(unsigned k=0;k<256;++k) { assert(mem[k]==0xA5); }
        ++checks;
    }
    // Flip every packet byte; each single-byte mutation must be rejected.
    for(unsigned k=0;k<neptun_spectrum::packet_size;++k){mem[256+k]^=1;assert(!neptun_spectrum::read(mem,got));mem[256+k]^=1;++checks;}
    f.seq=UINT32_MAX;neptun_spectrum::publish(mem,f);assert(neptun_spectrum::read(mem,got)&&got.seq==UINT32_MAX);++checks;
    f.seq=1;neptun_spectrum::publish(mem,f);assert(neptun_spectrum::read(mem,got)&&got.seq==1);++checks;
    std::printf("P07A HOST PASS: %u checks; reference DFT, not native ARM FFT\n",checks);
}
