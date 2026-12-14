// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "f12_feature_transaction.hpp"
// Synthetic/authorized lab envelope reference. No radio, hardware or DMA driver.
// Input is the same Q4 envelope consumed by FeatureTransaction. Output is a
// private, bounded PCM block. Never transmit unvalidated or missing data.
namespace neptun::f12::audio {
class CausalPcm {
    static constexpr unsigned ratio=25,taps=41,capacity=16;
    // 121-tap Kaiser (beta 8.6), 96 kHz design rate, 10 kHz cutoff,
    // three 3/4 rational phases, Q15; each phase sums exactly 32768.
    static constexpr int16_t h[3][taps]={
        {1,-1,-5,14,0,-43,54,45,-175,97,251,-452,0,827,-848,-618,2215,-1214,-3541,9540,20474,9540,-3541,-1214,2215,-618,-848,827,0,-452,251,97,-175,45,54,-43,0,14,-5,-1,1},
        {1,-3,-1,18,-20,-28,87,-35,-157,245,52,-525,447,493,-1311,463,1968,-3152,-794,15045,19028,3842,-4194,723,1576,-1264,-142,784,-366,-220,315,-58,-122,88,8,-38,14,6,-5,0,0},
        {0,-5,6,14,-38,8,88,-122,-58,315,-220,-366,784,-142,-1264,1576,723,-4194,3842,19028,15045,-794,-3152,1968,463,-1311,493,447,-525,52,245,-157,-35,87,-28,-20,18,-1,-3,1,0}};
    // Unsigned CIC modular arithmetic is defined, including integrator wrap.
    // Cascaded CIC3 /25, CIC6 /5. Each normalized stage has
    // max_envelope/2 * 15625 = 22,625,000 < 2^32.
    uint32_t a_=0,b_=0,c_=0,d1_=0,d2_=0,d3_=0;
    uint32_t integ_[6]{},comb_[6]{};
    unsigned dec_=0,warm_=0,dec2_=0,warm2_=0,phase_=0,head_=0;
    int32_t history_[taps]{};
    int32_t prev_x_=0,prev_y_=0;
    bool initialized_=false,active_=false,valid_=false,fault_=false;
    BlockKey key_{};unsigned used_=0,produced_=0;
    int16_t out_[capacity]{};
    void reset_filter(){a_=b_=c_=d1_=d2_=d3_=0;dec_=warm_=dec2_=warm2_=phase_=head_=0;for(unsigned j=0;j<6;++j)integ_[j]=comb_[j]=0;prev_x_=prev_y_=0;initialized_=false;}
    bool reject(bool ownership=false){active_=valid_=false;produced_=0;reset_filter();fault_|=ownership;return false;}
    bool consume(uint16_t env){
        a_+=uint32_t(env>>1); b_+=a_; c_+=b_;
        if(++dec_!=ratio)return true;
        dec_=0;const uint32_t u=c_-d1_;d1_=c_;const uint32_t v=u-d2_;d2_=u;const uint32_t w=v-d3_;d3_=v;
        if(warm_<3){++warm_;if(warm_<3)return true;}
        uint32_t z2=(w+7812u)/15625u;
        if(z2>1448u)return reject();
        for(auto& i:integ_){i+=z2;z2=i;}
        if(++dec2_!=5)return true;
        dec2_=0;
        for(auto& d:comb_){const uint32_t t=z2-d;d=z2;z2=t;}
        if(warm2_<6){++warm2_;if(warm2_<6)return true;}
        if(z2>22625000u)return reject();
        const int32_t x=int32_t((z2+345u)/691u);
        if(x>32768)return reject();
        if(!initialized_){for(auto& s:history_)s=x;prev_x_=x;initialized_=true;}
        head_=head_?head_-1:taps-1;history_[head_]=x;
        if(phase_<3){
            int32_t dot=0;unsigned k=head_;
            for(unsigned j=0;j<taps;++j){dot+=history_[k]*int32_t(h[phase_][j]);if(++k==taps)k=0;}
            const int32_t z=dot/32768;
            // 20 Hz causal DC-block at 24 kHz. Use signed wide product only
            // at output rate; output saturation is not fed back into state.
            const int32_t y=int32_t(int64_t(prev_y_)*32597/32768)+z-prev_x_;
            prev_x_=z;prev_y_=y;
            if(produced_>=capacity)return reject();
            out_[produced_++]=int16_t(y>32767?32767:y< -32768?-32768:y);
            phase_+=4;
        }
        phase_-=3;return true;
    }
public:
    CausalPcm()=default;
    CausalPcm(const CausalPcm&)=delete;CausalPcm& operator=(const CausalPcm&)=delete;
    void gap(){reject();}
    bool begin(const BlockKey& k,bool continuous){
        if(fault_||active_||!k.context.valid()||k.context.fs!=4000000u||!k.sequence||k.sequence<=key_.sequence||
           k.context.epoch<key_.context.epoch||(key_.sequence&&k.context.epoch==key_.context.epoch&&!k.context.same(key_.context))||
           !k.count||k.count>max_block||k.first>UINT64_MAX-k.count)return reject();
        if(!valid_||!continuous||!key_.context.same(k.context)||k.sequence!=key_.sequence+1u||k.first!=key_.first+key_.count)reset_filter();
        key_=k;used_=produced_=0;active_=true;valid_=false;return true;
    }
    bool push(uint16_t a){if(!active_||used_>=key_.count||a>max_envelope)return reject();++used_;return consume(a);}
    bool finish(const BlockEvidence& e){
        if(!e.ownership_known)return reject(true);
        if(fault_||!active_||used_!=key_.count||e.sequence!=key_.sequence||e.epoch!=key_.context.epoch||!e.complete||!e.immutable||!e.valid)return reject();
        active_=false;valid_=true;return true;
    }
    // Private read; same serialized lifetime as FeatureTransaction::read.
    const int16_t* read(uint32_t seq,uint32_t epoch,unsigned& n)const{
        n=0;if(!valid_||fault_||seq!=key_.sequence||epoch!=key_.context.epoch)return nullptr;n=produced_;return out_;
    }
};
static_assert(sizeof(CausalPcm)<=384,"bounded reference PCM state");
} // namespace neptun::f12::audio
