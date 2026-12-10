// SPDX-License-Identifier: GPL-2.0-or-later
// HOST ONLY: simulated coherent DMA snapshots, portable SIMD arithmetic,
// independent test FFT. Target must bind the existing qualified stock FFT.
#include "narrow_capture.hpp"
#include "dma_continuity.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <complex>
#include <algorithm>
using namespace neptun_f11;
struct W {
    struct C{float re,im;};C work[2048]{};float weights[2048]{},power[2048]{};unsigned log2n{};float scale{};
    void prepare(unsigned n,unsigned w){log2n=0;while((1u<<log2n)<n)++log2n;for(unsigned i=0;i<n;++i){const double x=2*std::acos(-1.0)*i/n;weights[i]=w==0?1.0f:w==1?float(.5-.5*std::cos(x)):float(.21557895-.41663158*std::cos(x)+.277263158*std::cos(2*x)-.083578947*std::cos(3*x)+.006947368*std::cos(4*x));}scale=1.0f/(n*(w==0?1.0f:w==1?.5f:.21557895f));}
};
static unsigned rev(unsigned k,unsigned bits){unsigned r=0;while(bits--){r=(r<<1)|(k&1);k>>=1;}return r;}
static void fft(W& w){const unsigned n=1u<<w.log2n;for(unsigned len=2;len<=n;len*=2)for(unsigned k=0;k<len/2;++k){const auto ph=std::polar(1.0,-2*std::acos(-1.0)*k/len);for(unsigned j=k;j<n;j+=len){auto a=w.work[j],b=w.work[j+len/2];auto x=std::complex<double>(a.re,a.im),y=std::complex<double>(b.re,b.im)*ph;w.work[j]={float((x+y).real()),float((x+y).imag())};w.work[j+len/2]={float((x-y).real()),float((x-y).imag())};}}}
static uint8_t quant(float p){if(p<=1e-8f)return 0;if(p>=1)return 80;return uint8_t(std::max(0,std::min(80,int(std::lround(80+10*std::log10(p))))));}

struct MockRing {
    std::complex<int8_t> raw[2048]{};
    unsigned index=0, seq=0, armed=0, retired=0, reads=0;
    unsigned d=2, n=256, fail_read=0, fail_arm=0, fail_stop=0, wrong_seq=0;
    bool active=false, fault=false;
    RxStatus arm(unsigned epoch){
        assert(!active);++armed;assert(epoch==armed);seq=0;index=0;
        if(fail_arm==epoch)return RxStatus::NoData;
        active=true;return RxStatus::Complete;
    }
    RxStatus read(uint32_t& s){
        assert(active);++reads;
        if(fail_read==reads)return RxStatus::DmaError;
        for(auto& x:raw){const double ph=2*std::acos(-1.0)*(n/8)*double(index++)/(n*d);x={int8_t(std::lround(64*std::cos(ph))),int8_t(std::lround(64*std::sin(ph)))};}
        s=++seq;if(wrong_seq==reads)++s;return RxStatus::Complete;
    }
    const std::complex<int8_t>* samples()const{return raw;}
    RxStatus retire(){assert(active);active=false;++retired;if(fail_stop==retired){fault=true;return RxStatus::OwnershipFault;}return RxStatus::Complete;}
    bool quiet()const{return !active&&!fault;}
};
int main(){unsigned checked=0,fft_calls=0,blocks=0;
    for(unsigned shift=1;shift<=9;++shift)for(unsigned n:{256u,512u,1024u,2048u})for(unsigned w=0;w<3;++w){
        const unsigned d=1u<<shift;Plan p{2500000u/(2*d),shift,n};
        MockRing r;r.d=d;r.n=n;W ws;SimdHalfband19Backend fir;uint8_t out[2048];std::fill_n(out,2048,255);
        const unsigned avg=(shift==9&&n==2048)?8:2;
        const auto transform=[&](W& w0){assert(r.quiet());++fft_calls;fft(w0);};
        assert(acquire_narrow(r,fir,ws,p,w,avg,rev,transform,quant,out,n)==RxStatus::Complete);
        assert(r.armed==avg&&r.retired==avg&&r.quiet());
        const auto max=std::max_element(out,out+n);assert(out[n/2+n/8]==*max&&*max>=73&&*max<=75);
        ++checked;blocks+=r.reads;
    }
    for(unsigned kind=0;kind<4;++kind){
        MockRing r;W ws;SimdHalfband19Backend fir;uint8_t out[2048];std::fill_n(out,2048,255);
        if(kind==0)r.fail_arm=1;
        if(kind==1)r.fail_read=1;
        if(kind==2)r.wrong_seq=1;
        if(kind==3)r.fail_stop=1;
        const auto transform=[](W&){assert(false);};
        const auto s=acquire_narrow(r,fir,ws,Plan{625000,1,256},0,1,rev,transform,quant,out,256);
        assert(s==(kind==1?RxStatus::DmaError:kind==3?RxStatus::OwnershipFault:RxStatus::NoData));
        assert(r.retired==(kind==0?0u:1u));for(auto v:out)assert(v==255);
    }
    std::printf("NARROW_CAPTURE HOST: %u modes, %u blocks, %u FFTs; 4 failed-path retirement checks PASS\n",checked,blocks,fft_calls);
}
