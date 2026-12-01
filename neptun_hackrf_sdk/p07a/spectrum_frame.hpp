// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <cmath>
namespace neptun_dsp {
constexpr std::size_t bins=256;
using Complex=std::complex<float>;
using Block=std::array<Complex,bins>;
using Power=std::array<float,bins>;
static_assert(sizeof(Block)==2048&&sizeof(Power)==1024,"workspace sizes");
constexpr std::size_t reverse8(std::size_t x){std::size_t y=0;for(unsigned i=0;i<8;++i){y=(y<<1)|(x&1u);x>>=1;}return y;}
template<class Sample,class Transform>
void spectrum(Block& work,Power& out,Sample sample,Transform transform){
    for(std::size_t n=0;n<bins;++n)work[reverse8(n)]=sample(n);
    transform(work);
    for(std::size_t k=0;k<bins;++k){const auto v=work[(k+bins/2)%bins]*(1.0f/256.0f);out[k]=v.real()*v.real()+v.imag()*v.imag();}
}
inline Complex synthetic(std::size_t n){
    switch(n&3u){case 0:return {0.75f,0.0f};case 1:return {0.0f,0.25f};case 2:return {-0.75f,0.0f};default:return {0.0f,-0.25f};}
}
inline uint8_t quantize(float p){
    if(!(p>1e-8f))return 0;
    if(p>=1.0f)return 80;
    const float q=80.0f+10.0f*std::log10(p);
    return q>0.0f?static_cast<uint8_t>(q+0.5f):0u;
}
inline void reduce(const Power& p,uint8_t (&bars)[128]){
    for(unsigned i=0;i<128;++i)bars[i]=quantize(p[2*i]>p[2*i+1]?p[2*i]:p[2*i+1]);
}
}
