// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "narrow_fft_bridge.hpp"
namespace neptun_f11 {
enum class RxStatus : uint8_t { Complete, NoData, DmaError, OwnershipFault };
// The transport owns real hardware and raw slots. It supplies an immutable
// copy of each consecutive block and proves retirement; no synthetic sequence
// or quiet flag is produced here. One FFT is acquired per bounded session.
template<class Ring,class Workspace,class Reverse,class FFT,class Quantize>
RxStatus acquire_narrow(Ring& rx,SimdHalfband19Backend& fir,Workspace& ws,
    Plan p,unsigned window,unsigned avg,Reverse reverse,FFT fft,Quantize quantize,
    uint8_t* out,unsigned extent){
    NarrowFftBridge<SimdHalfband19Backend,Workspace> bridge(fir,ws);
    if(!out||extent<p.fft||!bridge.begin(p,window,avg))return RxStatus::NoData;
    for(unsigned epoch=1;epoch<=avg;++epoch){
        if(!bridge.begin_frame(epoch,1))return RxStatus::NoData;
        auto s=rx.arm(epoch);
        if(s!=RxStatus::Complete)return rx.quiet()?s:RxStatus::OwnershipFault;
        while(!bridge.frame_ready()){
            uint32_t seq=0;
            s=rx.read(seq);
            if(s!=RxStatus::Complete)break;
            if(!bridge.feed(epoch,seq,rx.samples(),block_samples,reverse)){
                s=RxStatus::NoData;break;
            }
        }
        // Every armed path goes through physical retirement, even if FIR or
        // the transport rejects data. No FFT while the raw session is active.
        const auto retired=rx.retire();
        if(retired==RxStatus::OwnershipFault||!rx.quiet()){
            bridge.invalidate();return RxStatus::OwnershipFault;
        }
        if(retired!=RxStatus::Complete){bridge.invalidate();return retired;}
        if(s!=RxStatus::Complete){bridge.invalidate();return s;}
        if(!bridge.finish_frame(epoch,true,fft,quantize,out,extent))return RxStatus::NoData;
    }
    return bridge.ready()?RxStatus::Complete:RxStatus::NoData;
}
}
