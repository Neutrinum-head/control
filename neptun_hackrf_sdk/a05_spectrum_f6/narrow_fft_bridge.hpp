// SPDX-License-Identifier: GPL-2.0-or-later
// Candidate binding from a validated contiguous FIR frame into the existing
// NEPTUN target FFT workspace. No second FFT or frame-sized I/Q array.
// Hardware ownership, sample integrity and physical retirement are supplied
// by the RX adapter; this class never grants ownership or asserts quiet.
#pragma once
#include "narrow_plan.hpp"
#include "simd_halfband19.hpp"
namespace neptun_f11 {
template<class Backend,class Workspace> class NarrowFftBridge {
    Collector<Backend> collector_;
    Workspace& ws_;
    Plan plan_{};
    unsigned avg_{},done_{};
    uint32_t epoch_{};
    bool active_{},frame_{},ready_{};
public:
    NarrowFftBridge(Backend& fir,Workspace& ws):collector_(fir),ws_(ws){}
    void invalidate(){collector_.invalidate();active_=frame_=ready_=false;done_=0;}
    bool begin(Plan p,unsigned w,unsigned avg){
        invalidate();
        if(!p.valid()||w>2||(avg!=1&&avg!=2&&avg!=4&&avg!=8))return false;
        plan_=p;avg_=avg;
        ws_.prepare(p.fft,w);active_=true;return true;
    }
    bool begin_frame(uint32_t epoch,uint32_t seq){
        if(!active_||frame_||done_>=avg_||epoch<=epoch_||!collector_.begin(plan_,epoch,seq)){invalidate();return false;}
        epoch_=epoch;frame_=true;return true;
    }
    template<class Raw,class BitReverse> bool feed(uint32_t epoch,uint32_t seq,const Raw* raw,unsigned n,BitReverse reverse){
        if(!active_||!frame_||collector_.ready()){invalidate();return false;}
        const bool ok=collector_.feed(epoch,seq,raw,n,[&](unsigned k,IQ16 v){
            const unsigned dst=reverse(k,ws_.log2n);
            if(dst>=plan_.fft)return false;
            // Existing target path C8/128. FIR input C8*128 -> Q14;
            // keep the same physical scaling after unity-gain filtering.
            const float w=ws_.weights[k]*(1.0f/16384.0f);
            ws_.work[dst]={float(v.i)*w,float(v.q)*w};
            return true;
        });
        if(!ok)invalidate();
        return ok;
    }
    bool frame_ready()const{return active_&&frame_&&collector_.ready();}
    // Adapter must call only after actual verified stop/retirement of the
    // same epoch and no rejected raw blocks; this is not a stop operation.
    template<class FFT,class Quantize> bool finish_frame(uint32_t epoch,bool retired,FFT fft,Quantize quantize,uint8_t* out,unsigned count){
        if(!frame_ready()||epoch!=epoch_||!retired||!out||count<plan_.fft){invalidate();return false;}
        fft(ws_);const unsigned n=plan_.fft,mask=n-1;const float inv=1.0f/float(avg_);
        for(unsigned k=0;k<n;++k){
            const auto v=ws_.work[(k+n/2)&mask];
            const float re=v.re*ws_.scale,im=v.im*ws_.scale,p=re*re+im*im;
            const float sum=done_?ws_.power[k]+p:p;
            if(done_+1==avg_)out[k]=quantize(sum*inv);else ws_.power[k]=sum;
        }
        frame_=false;++done_;
        if(done_==avg_){active_=false;ready_=true;}
        return true;
    }
    bool ready()const{return ready_;}
    unsigned completed()const{return done_;}
};
}
