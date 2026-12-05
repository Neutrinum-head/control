// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../a08_4c_f1/compact_numeric.hpp"
namespace neptun_indicator::local_format {
namespace pv=neptun_indicator::presentation;
// Bytewise initialization prevents an anonymous aggregate constant template.
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline void decimal(pv::Db10 code,char (&out)[8]){
    for(unsigned i=0;i<8;++i)static_cast<volatile char&>(out[i])=0;
    if(!pv::finite(code)){
        const char* s=code==pv::zero_power?"ZERO":code==pv::below_range?"LOW":code==pv::above_range?"HIGH":"----";
        for(unsigned i=0;s[i];++i)out[i]=s[i];
        return;
    }
    int32_t n=code;unsigned k=0;
    if(n<0){out[k++]='-';n=-n;}
    uint32_t whole=uint32_t(n)/10u,divisor=1000;
    while(divisor>whole&&divisor>1)divisor/=10;
    while(divisor){out[k++]=char('0'+whole/divisor);whole%=divisor;divisor/=10;}
    out[k++]='.';out[k++]=char('0'+uint32_t(n)%10u);
}
}
