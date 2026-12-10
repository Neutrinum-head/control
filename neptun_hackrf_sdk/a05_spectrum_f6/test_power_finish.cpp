// SPDX-License-Identifier: GPL-2.0-or-later
#include "power_finish.hpp"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <random>
struct Workspace {struct IQ{float re,im;}; IQ work[2048];float power[2048];float scale;};
struct Quantizer {unsigned char operator()(float p)const{if(!(p>1e-8f))return 0;if(p>=1.f)return 80;const float q=80.f+10.f*std::log10(p);return q>0.f?static_cast<unsigned char>(q+0.5f):0;}};
struct Progress {unsigned calls=0;void operator()(){++calls;}};
// Independent pre-consolidation wide loop. Compare power bits, not tolerances.
__attribute__((noinline,noclone,optimize("fp-contract=off"))) static void reference(Workspace& ws,unsigned n,unsigned j,unsigned avg,unsigned char* out,Progress& progress){
    const float scale=ws.scale,inv=1.0f/float(avg);const unsigned mask=n-1;
    for(unsigned k=0;k<n;++k){if(!(k&63u))progress();const auto& v=ws.work[(k+n/2)&mask];const float re=v.re*scale,im=v.im*scale;const float p=re*re+im*im;const float sum=j?ws.power[k]+p:p;if(j+1==avg)out[k]=Quantizer{}(sum*inv);else ws.power[k]=sum;}
}
int main(){
    Workspace ref{},got{},quiet{};unsigned char a[2048],b[2048],c[2048];std::mt19937 rng(0x4e455054);unsigned cases=0;uint64_t compared=0;
    for(unsigned n:{256u,512u,1024u,2048u})for(unsigned avg:{1u,2u,4u,8u})for(unsigned w=0;w<3;++w)for(unsigned trial=0;trial<16;++trial){
        ref.scale=got.scale=quiet.scale=1.f/(n*(w==0?1.f:w==1?.5f:.21557895f));
        std::memset(a,255,sizeof a);std::memset(b,255,sizeof b);std::memset(c,255,sizeof c);
        for(unsigned j=0;j<avg;++j){
            for(unsigned k=0;k<n;++k){Workspace::IQ v{float(int(rng()%65536)-32768)/64.f,float(int(rng()%65536)-32768)/64.f};ref.work[k]=got.work[k]=quiet.work[k]=v;}
            Progress p,q;neptun_power::NoProgress silent;
            reference(ref,n,j,avg,a,p);
            neptun_power::accumulate(got,n,j,avg,Quantizer{},b,q);
            neptun_power::accumulate(quiet,n,j,avg,Quantizer{},c,silent);
            assert(p.calls==n/64&&q.calls==p.calls);
            if(j+1<avg){assert(std::memcmp(ref.power,got.power,n*sizeof(float))==0);assert(std::memcmp(ref.power,quiet.power,n*sizeof(float))==0);}
            assert(std::memcmp(a,b,sizeof a)==0&&std::memcmp(a,c,sizeof a)==0);
            compared+=n;
        }
        ++cases;
    }
    std::printf("SHARED POWER: %u cases, %llu bins, exact accumulators/output/progress PASS\n",cases,(unsigned long long)compared);
}
