// SPDX-License-Identifier: GPL-2.0-or-later
// Generic RF laboratory diagnostic: aggregate occupancy only, no symbols or IDs.
#pragma once
#include <cstdint>
namespace neptun_mod {
struct View {
    uint8_t iq[32]{},phase[32]{};
    uint16_t cv2=0,kurt=0,r1sq=0,count=0;
};
inline void mark(uint8_t* bits,unsigned x,unsigned y){
    const unsigned n=y*16u+x;
    bits[n/8u]|=uint8_t(1u<<(n%8u));
}
inline unsigned phase_bin(int32_t re,int32_t im){
    const unsigned a=unsigned(re<0?-re:re),b=unsigned(im<0?-im:im);
    const unsigned q=a+b?4u*b/(a+b):0;
    const int v=re>=0?int(q):8-int(q);
    const int x=8+(im<0?-v:v);
    return unsigned(x>15?15:x);
}
inline uint16_t percent(float x,unsigned cap){
    if(!(x>0.0f))return 0;
    if(x>=float(cap)/100.0f)return uint16_t(cap);
    return uint16_t(x*100.0f+0.5f);
}
struct Accumulator {
    View cells{};
    uint32_t count=0,sum_p=0,sum_a=0,pair_p=0,prev_p=0;
    uint64_t sum_p2=0;
    int32_t re_sum=0,im_sum=0,pi=0,pq=0;
    void reset(){*this=Accumulator{};}
    void push(int32_t i,int32_t q,uint32_t p,uint32_t env_q4){
        // Bounded by the caller's 2048 signed C8 raw samples.
        ++count;sum_p+=p;sum_a+=env_q4;sum_p2+=uint64_t(p)*p;
        if(p){
            mark(cells.iq,unsigned(i+128)/16u,unsigned(q+128)/16u);
            if(prev_p){
                const int32_t re=pi*i+pq*q,im=pi*q-pq*i;
                const unsigned y=env_q4/181u;
                mark(cells.phase,phase_bin(re,im),y>15?15:y);
                re_sum+=re;im_sum+=im;pair_p+=prev_p+p;
            }
        }
        pi=i;pq=q;prev_p=p;
    }
    void finish(View& v)const{
        v={};
        if(count!=2048u||!sum_p||!sum_a)return;
        v=cells;v.count=uint16_t(count);
        const float p=float(sum_p)/float(count);
        const float a=float(sum_a)/(16.0f*float(count));
        v.cv2=percent(p/(a*a)-1.0f,999);
        v.kurt=percent((float(sum_p2)/float(count))/(p*p),999);
        if(pair_p){
            const float re=2.0f*float(re_sum)/float(pair_p);
            const float im=2.0f*float(im_sum)/float(pair_p);
            v.r1sq=percent(re*re+im*im,100);
        }
    }
};
inline bool valid(const View& v){
    if(v.count==2048u)return v.cv2<=999&&v.kurt<=999&&v.r1sq<=100;
    if(v.count||v.cv2||v.kurt||v.r1sq)return false;
    for(unsigned k=0;k<32;++k)if(v.iq[k]||v.phase[k])return false;
    return true;
}
} // namespace neptun_mod
