// SPDX-License-Identifier: GPL-2.0-or-later
// Compile-only qualification of the existing laboratory capture bridge.
// Not registered as an app or invoked by CI. No IPC or audio integration.
#include "../a08_live/lab_capture.hpp"
#include "bench_transaction.hpp"
namespace lc=neptun_indicator::lab_capture;
namespace bm=neptun_indicator::bounded;
lc::Status qualify_existing_bridge(bool owned,bm::Block& out){
    return lc::acquire<bm::Path::FloatCorrected>(owned,out);
}

// Native implementation of the same transaction tested on host. Invoked only
// by an eventual authorized lab image owner, not by CI or a registered PPMA.
namespace neptun_indicator::bench_transaction {
bool serve_native_lab(neptun_ipc::IndicatorProducer& producer,ch::State& channel,
                      uint64_t& sequence,Context context,Stamp (*clock)()){
    if(!clock)return false;
    auto acquire=[&](bm::Block& out){
        const auto status=lab_capture::acquire<bm::Path::FloatCorrected>(context.owned_and_authorized,out);
        if(status==lab_capture::Status::Complete)return Capture::Complete;
        if(status==lab_capture::Status::NoData)return Capture::NoData;
        if(status==lab_capture::Status::DmaError)return Capture::DmaError;
        return Capture::Fault;
    };
    return serve(producer,channel,sequence,context,acquire,clock);
}
}
