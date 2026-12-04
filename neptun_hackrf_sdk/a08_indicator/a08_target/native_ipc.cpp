// SPDX-License-Identifier: GPL-2.0-or-later
// Exact SDK binding of the pinned CORE transport; caller owns lifecycle.
// No active doorbell, capture or hardware execution in this component test.
#include "portapack_shared_memory.hpp"
#include "ipc_display.hpp"
namespace neptun_indicator::native_ipc {
static_assert(sizeof(shared_memory.bb_data.data)==512,"exact SDK shared extent");
neptun_ipc::SharedWindow bind_window(){
    return neptun_ipc::SharedWindow(shared_memory.bb_data.data,sizeof(shared_memory.bb_data.data));
}
ipc_display::Outcome collect_display(neptun_ipc::IndicatorClient& client,bool transport_done,
    uint64_t profile,uint64_t channel,uint64_t previous_sequence,
    ipc_display::Timing timing,ipc_display::Received& out){
    neptun_ipc::IndicatorResult result{};
    auto status=neptun_ipc::Status::Fault;
    const bool ok=client.collect(transport_done,result,status);
    return ipc_display::map(ok,status,result,profile,channel,client.identity().epoch,previous_sequence,timing,out);
}
}
