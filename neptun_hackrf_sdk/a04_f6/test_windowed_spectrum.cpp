// SPDX-License-Identifier: GPL-2.0-or-later
#include "windowed_spectrum.hpp"
#include <cassert>
#include <cstdio>
#include <cmath>
void transform(neptun_dsp::Block& x){
    neptun_dsp::Block y{};
    for(unsigned k=0;k<256;++k)for(unsigned n=0;n<256;++n){
        const double a=-6.283185307179586*k*n/256.0;
        y[k]+=x[neptun_dsp::reverse8(n)]*neptun_dsp::Complex(float(std::cos(a)),float(std::sin(a)));
    }
    x=y;
}
int main(){
    neptun_dsp::Block work{};neptun_dsp::Power p{};
    double sum=0,sq=0;for(float w:neptun_window::hann){sum+=w;sq+=w*w;}
    assert(std::abs(sum-256)<0.001&&std::abs(256*sq/(sum*sum)-1.5)<0.0001);
    for(unsigned w=0;w<2;++w)for(unsigned blocks=1;blocks<=8;blocks*=2){
        neptun_window::measure(work,p,blocks,w!=0,[](unsigned j,unsigned n){
            const double a=6.283185307179586*16*n/256.0;
            const float amp=(j&1u)?0.25f:0.5f;
            return neptun_dsp::Complex(amp*float(std::cos(a)),amp*float(std::sin(a)));
        },transform);
        const float expected=blocks==1?0.25f:0.15625f;
        assert(std::abs(p[144]-expected)<0.0001f&&p[112]<1e-8f);
    }
    std::puts("F6 WINDOW AND LINEAR POWER AVG HOST PASS");
}
