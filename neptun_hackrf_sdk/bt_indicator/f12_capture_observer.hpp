// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "f12_finite_capture.hpp"
// Laboratory observer for the exact #59 filter geometry. The actual hardware
// owner must establish buffer retirement before this interface can be used.
namespace neptun::f12 {
class CaptureObserver {
    FiniteCapture engine_{};
    unsigned expected_=0;
public:
    bool begin(uint32_t sequence,Context context,bool native4){
        // This is a relative index within an independent block, not RF time.
        if(context.fs!=4000000u){engine_.gap();return false;}
        expected_=native4?2034u:398u;
        return engine_.begin({sequence,context,0,uint16_t(expected_)});
    }
    void sample(uint16_t a){engine_.sample(a);}
    void window(unsigned count,uint32_t sum,uint32_t sum2){engine_.window({count,sum,sum2});}
    bool finish(BlockEvidence e,bool clipped,unsigned actual_count){
        if(clipped||actual_count!=expected_)e.valid=false;
        return engine_.finish(e);
    }
    void gap(){engine_.gap();}
    bool read(uint32_t sequence,uint32_t epoch,Features& out)const{return engine_.read(sequence,epoch,out);}
    FeatureState state()const{return engine_.state();}
};
}
