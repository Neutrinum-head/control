// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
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
}
