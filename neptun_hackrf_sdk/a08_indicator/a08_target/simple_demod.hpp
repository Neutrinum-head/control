// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <cstddef>
namespace neptun_indicator::simple_demod {
enum class Mode:uint8_t {Off, AM, FM};
// One finite block of already selected, warm filtered IQ. AM reuses Q8
// envelope. FM is a small-angle discriminator, not an exact phase meter.
// Output: signed PCM at nominal 24 kHz; boxcar decimation (monitor quality).
// Never join across a capture gap. The owner may publish only after the
// entire block has passed its existing validation and DMA retirement.
template<uint32_t FixedRate=0>
class BasicDemod {
    static_assert(FixedRate==0||FixedRate==384000,"qualified fixed clock");
    uint32_t rate_{},phase_{},count_{};
    float sum_{},weight_{},pi_{},pq_{},pp_{},gain_{},dc_{};
    Mode mode_{Mode::Off};
    bool previous_{},dc_valid_{};
public:
    static constexpr uint32_t output_rate=24000;
    bool begin(Mode mode,uint32_t rate){
        mode_=Mode::Off;phase_=count_=0;sum_=weight_=pi_=pq_=pp_=dc_=0;
        previous_=dc_valid_=false;
        if((mode!=Mode::AM&&mode!=Mode::FM)||
           (rate!=384000&&rate!=2500000&&rate!=5000000&&rate!=10000000&&rate!=20000000))return false;
        if constexpr(FixedRate){if(rate!=FixedRate)return false;}
        rate_=rate;mode_=mode;
        // FM full-scale nominal deviation 75 kHz. No per-sample trig.
        gain_=float(rate)*(32767.0f/471238.898f);
        return true;
    }
    // The caller supplies p=i*i+q*q and env=round(256*sqrt(p)), already
    // computed by band_moments. i,q are in ADC units. Invalid samples
    // invalidate the whole block; no partial output may be published.
    bool push(float i,float q,float p,uint32_t env,int16_t& out,bool& ready){
        ready=false;
        if(mode_==Mode::Off)return false;
        if(!(p>=0&&p<=32768.0f&&i>=-182&&i<=182&&q>=-182&&q<=182)||env>46341){mode_=Mode::Off;return false;}
        if(mode_==Mode::AM)sum_+=float(env)*0.5f;
        else {
            // Weighted small-angle discriminator. Accumulate cross and
            // max power; normalize ONCE per output sample, not per IQ.
            if(previous_&&p>=1.0f&&pp_>=1.0f){
                sum_+=pi_*q-pq_*i;weight_+=p>pp_?p:pp_;
            }
            pi_=i;pq_=q;pp_=p;previous_=true;
        }
        ++count_;
        if constexpr(FixedRate==384000){
            // 384000/24000 is exactly 16; no generic phase accumulator.
            if(count_<16)return true;
        }else{
            phase_+=output_rate;
            if(phase_<rate_)return true;
            phase_-=rate_;
        }
        const float gain=FixedRate?float(FixedRate)*(32767.0f/471238.898f):gain_;
        const float x=mode_==Mode::AM?(FixedRate?sum_*0.0625f:sum_/float(count_)):weight_>0?(sum_/weight_)*gain:0.0f;
        sum_=weight_=0;count_=0;
        // Simple DC removal on the output clock, about 20 Hz cutoff.
        // Each finite block starts independently, with no fabricated tail.
        if(!dc_valid_){dc_=x;dc_valid_=true;}
        const float y=x-dc_;dc_+=y*0.00522f;
        out=int16_t(y>=32767.0f?32767:y<=-32768.0f?-32768:int32_t(y));
        ready=true;return true;
    }
};
using Demod=BasicDemod<0>;
using WindowDemod=BasicDemod<384000>;
static_assert(sizeof(Demod)<=48&&sizeof(WindowDemod)<=48,"bounded demod state");
// Private finite-visit staging. Read is unavailable until all expected
// samples are processed and the caller certifies the original measurement.
// No hardware ownership or audio DMA is inferred from this object.
class Visit {
    Demod demod_{};
    int16_t pcm_[20]; // floor(2048*24000/2500000) <= 19
    uint16_t expected_{},seen_{};
    uint8_t used_{};
    bool collecting_{},valid_{};
public:
    void discard(){collecting_=valid_=false;expected_=seen_=used_=0;}
    bool begin(Mode mode,uint32_t rate,unsigned expected){
        discard();
        if(!expected||expected>2048||rate<2500000||!demod_.begin(mode,rate))return false;
        expected_=uint16_t(expected);collecting_=true;return true;
    }
    bool push(float i,float q,float p,uint32_t env){
        if(!collecting_||seen_>=expected_){discard();return false;}
        int16_t sample=0;bool ready=false;
        if(!demod_.push(i,q,p,env,sample,ready)){discard();return false;}
        ++seen_;
        if(ready){
            if(used_>=20){discard();return false;}
            pcm_[used_++]=sample;
        }
        return true;
    }
    bool finish(bool qualified){
        if(!collecting_||!qualified||seen_!=expected_){discard();return false;}
        collecting_=false;valid_=true;return true;
    }
    unsigned size()const{return valid_?used_:0;}
    const int16_t* data()const{return valid_?pcm_:nullptr;}
};
static_assert(sizeof(Visit)<=96,"bounded PCM visit state");
// Indicator-only HYB signature. Never reconstruct audio from incomplete IQ.
// Observe the existing warm, selected-band samples at 312.5 kHz. No state
// survives a finite capture or changes channel. Power is supplied by DSP.
struct HybridSignature {uint8_t depth{};bool fm{};};
class Hybrid {
    unsigned expected_{},seen_{},stride_{},points_{},pairs_{};
    float low_{},high_{},pi_{},pq_{},pp_{};
    float min_c_{},max_c_{},min_d_{},max_d_{},sum_c_{},sum_d_{};
    HybridSignature signature_{};
public:
    void discard(){*this=Hybrid{};}
    bool begin(uint32_t rate,unsigned expected){
        discard();
        if(!expected||expected>2048||
           (rate!=2500000&&rate!=5000000&&rate!=10000000&&rate!=20000000))return false;
        expected_=expected;stride_=rate/312500u;return true;
    }
    bool push(float i,float q,float p){
        if(!expected_||seen_>=expected_){discard();return false;}
        if((seen_++&(stride_-1u))!=0)return true;
        if(!(p>=0&&p<=32768.0f&&i>=-182&&i<=182&&q>=-182&&q<=182)){
            discard();return false;
        }
        if(!points_)low_=high_=p;
        else {if(p<low_)low_=p;if(p>high_)high_=p;}
        ++points_;
        // Both components of the normalized lag distinguish a change of
        // phase increment from a fixed offset, including near quadrature.
        // No division on the full-rate IQ path. Low power breaks continuity.
        if(p>=1.0f&&pp_>=1.0f){
            const float inv=1.0f/(p+pp_);
            const float c=(pi_*q-pq_*i)*inv,d=(pi_*i+pq_*q)*inv;
            if(!pairs_){min_c_=max_c_=c;min_d_=max_d_=d;}
            else{
                if(c<min_c_)min_c_=c;
                if(c>max_c_)max_c_=c;
                if(d<min_d_)min_d_=d;
                if(d>max_d_)max_d_=d;
            }
            sum_c_+=c;sum_d_+=d;++pairs_;
        }
        pi_=i;pq_=q;pp_=p;return true;
    }
    bool finish(bool qualified){
        signature_={};
        if(!qualified||!expected_||seen_!=expected_){discard();return false;}
        expected_=0;
        if(points_<4||pairs_<3||high_<4.0f)return true;
        const float n=float(pairs_);
        // Reject an incoherent phase cloud. This is a heuristic confidence
        // test, not a calibrated modulation classifier or noise estimator.
        if(sum_c_*sum_c_+sum_d_*sum_d_<0.01f*n*n)return true;
        const float am=(high_-low_)/(high_+low_+1.0f);
        const float dc=max_c_-min_c_,dd=max_d_-min_d_;
        const float fm=dc>dd?dc:dd;
        const float a=am>0.06f?(am-0.06f)*384.0f:0.0f;
        const float f=fm>0.035f?(fm-0.035f)*768.0f:0.0f;
        const float v=a>f?a:f;
        if(v>=8.0f)signature_={uint8_t(v>192.0f?192.0f:v),f>a};
        return true;
    }
    HybridSignature signature()const{return signature_;}
};
static_assert(sizeof(Hybrid)<=96,"bounded HYB feature state");
// Synthetic modulation of the existing sonar, not replayed IQ or PCM.
// Preserve its pitch, stereo pairing and edge envelope. No additional
// audio transfer or buffer; distinct AM/FM texture at 375/750 Hz.
template<std::size_t N> inline void texture(uint32_t (&out)[N],HybridSignature s){
    if(!s.depth||s.depth>192)return;
    const unsigned half=s.fm?16u:32u,shift=s.fm?4u:5u;
    for(std::size_t j=0;j<N;++j){
        const unsigned ph=unsigned(j)&(2u*half-1u),tri=ph<half?ph:2u*half-ph;
        const unsigned gain=256u-((unsigned(s.depth)*tri)>>shift);
        const int32_t v=int32_t((out[j]&65535u)^32768u)-32768;
        const uint32_t u=uint16_t(v*int32_t(gain)/256);
        out[j]=u|(u<<16);
    }
}
}
