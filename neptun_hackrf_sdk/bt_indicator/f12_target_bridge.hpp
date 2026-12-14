// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "f12_capture_observer.hpp"
#include "f12_native_codec.hpp"
// Integration adapter for the serialized, finite #59 transport only.
// The native caller must establish the legacy ownership/retirement gates.
// This stage does not change RF scheduling or expose an RF classifier.
namespace neptun::f12::target {
inline Context context(uint32_t seq){
    // Per-transaction epoch; no cross-capture history. Thresholds intentionally
    // disable pulse decisions in the transport-only stage. Real thresholds
    // require a separate validated configuration; do not present timing.
    return {seq,4000000u,0,max_envelope,0};
}
inline bool geometry(bool native4,unsigned n){return n==(native4?2034u:398u);}
class CaptureSide {
    native::Producer producer_;
    CaptureObserver observer_{};
    Features result_{};
    native::Frame frame_{};
    uint32_t id_=0;
    bool observing_=false,native4_=false;
public:
    explicit CaptureSide(volatile native::Mailbox& m):producer_(m){}
    bool initialize(bool owned){return producer_.initialize(owned);}
    void fault(){producer_.fault();observer_.gap();observing_=false;}
    bool begin(uint32_t seq,bool previous_quiet){
        if(!producer_.begin(seq,seq,previous_quiet)){fault();return false;}
        observer_.gap();id_=seq;observing_=false;return true;
    }
    bool observe(uint32_t seq,bool native4,bool retired){
        if(!retired||seq!=id_||observing_||producer_.state()!=native::ProducerState::Prepared||!observer_.begin(seq,context(seq),native4)){fault();return false;}
        native4_=native4;observing_=true;return true;
    }
    CaptureObserver& observer(){return observer_;}
    bool finish(uint32_t seq,bool clipped,unsigned count,bool retired){
        if(!retired||seq!=id_||!observing_||producer_.state()!=native::ProducerState::Prepared){fault();return false;}
        observing_=false;
        if(clipped){
            if(count){fault();return false;}
            observer_.gap();return producer_.discard(retired);
        }
        if(!geometry(native4_,count)||!observer_.finish({seq,seq,true,true,true,retired},false,count)||
            !observer_.read(seq,seq,result_)||result_.scope.timing.widths||result_.scope.timing.periods||
            !native::make_frame(result_,frame_)||!producer_.publish(frame_,retired)){fault();return false;}
        return true;
    }
    bool no_data(uint32_t seq,bool retired){
        if(!retired||seq!=id_||observing_||producer_.state()!=native::ProducerState::Prepared){fault();return false;}
        observer_.gap();return producer_.discard(retired);
    }
    bool close(bool quiet){return producer_.close(quiet);}
};
class DisplaySide {
    volatile native::Mailbox& slot_;
    native::Consumer consumer_;
    Features latest_{};
    uint32_t last_=0;
    bool valid_=false,fault_=false;
    bool admit(uint32_t seq,bool quiet){valid_=false;if(fault_||!quiet||!seq||seq<=last_){fault_=true;return false;}return true;}
public:
    explicit DisplaySide(volatile native::Mailbox& m):slot_(m),consumer_(m){}
    void invalidate(){valid_=false;}
    bool accept(uint32_t seq,bool native4,unsigned count,bool quiet){
        if(!admit(seq,quiet)||!geometry(native4,count)){fault_=true;return false;}
        if(!consumer_.collect(seq,seq,quiet,[&](const native::Frame& frame){
            return native::decode_frame(frame,seq,context(seq),count,latest_)&&
                !latest_.scope.timing.widths&&!latest_.scope.timing.periods;
        })){fault_=true;return false;}
        last_=seq;valid_=true;return true;
    }
    bool absent(uint32_t seq,bool quiet){
        if(!admit(seq,quiet))return false;
        native::barrier();
        if(slot_.frame.descriptor[0]!=0||slot_.ack_sequence||slot_.ack_complement){fault_=true;return false;}
        last_=seq;return true;
    }
    // Private snapshot only; later UI may read it only for this capture.
    const Features* read(uint32_t seq)const{return valid_&&!fault_&&latest_.sequence==seq?&latest_:nullptr;}
};
} // namespace neptun::f12::target
