// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_power {
struct NoProgress {void operator()()const{}};
// Shared POWER/AVG/quantization, with original callback semantics.
template<class Workspace,class Quantizer,class Progress>
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((noinline,noclone))
#endif
void accumulate(Workspace& ws,unsigned n,unsigned j,unsigned avg,
                Quantizer quantize,unsigned char* out,Progress& progress){
    const float scale=ws.scale,inv=1.0f/float(avg);
    const unsigned mask=n-1;
    for(unsigned k=0;k<n;++k){
        if(!(k&63u))progress();
        const auto& v=ws.work[(k+n/2)&mask];
        const float re=v.re*scale,im=v.im*scale;
        const float p=re*re+im*im;
        const float sum=j?ws.power[k]+p:p;
        if(j+1==avg)out[k]=quantize(sum*inv);
        else ws.power[k]=sum;
    }
}
}
