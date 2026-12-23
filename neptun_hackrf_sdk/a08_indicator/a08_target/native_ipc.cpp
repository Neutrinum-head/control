// SPDX-License-Identifier: GPL-2.0-or-later
// Exact SDK binding of the pinned CORE transport; caller owns lifecycle.
// No active doorbell, capture or hardware execution in this component test.
#include "portapack_shared_memory.hpp"
#include "ipc_display.hpp"
#include "controller_audio.hpp"
#include "profile_setup_wire.hpp"
#include "rx_mailbox.hpp"
static_assert(sizeof(shared_memory.bb_data.data)==512,"exact SDK shared extent");
#if !defined(NEPTUN_REGISTERED_OWNER)
namespace neptun_indicator::native_ipc {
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

// This is the same controller exercised end-to-end on host. The eventual
// registered owner supplies the real transport completion and common clock.
namespace neptun_indicator::native_ipc {
bool collect_controlled(controller_audio::Controller& controller,bool completed,
    ipc_display::Timing timing,uint64_t now_us,uint64_t max_age_us){
    return controller.collect(completed,timing,now_us,max_age_us);
}
bool submit_controlled(controller_audio::Controller& controller,const neptun_ipc::IndicatorRequest& request){
    return controller.submit(request);
}
}
#endif // standalone binding probes only

#if defined(__ARM_ARCH_6M__)
#include "baseband_api.hpp"
namespace neptun_indicator::native_ipc {
static __attribute__((noipa)) bool transport_matches(bool ready){
    return shared_memory.baseband_ready==ready &&
        shared_memory.baseband_message==nullptr &&
        !shared_memory.m4_panic_msg[0] &&
        shared_memory.request_m4_performance_counter==0;
}
static bool native_transport_idle(){
    neptun_ipc::shared_barrier();
    return transport_matches(true);
}
// Only the serialized owner of the INDICATOR image can invoke this.
// True acknowledges SDK transport completion, not a valid measurement.
// The owner must subsequently collect with independently qualified timing.
bool setup_controlled(controller_audio::Controller& controller,
    const profile_setup::Identity& id,const channel::Settings& settings,bool image_owned,bool tone_metrics){
    if(!image_owned||!controller.editable()||controller.epoch()==UINT64_MAX||
       id.epoch!=controller.epoch()+1||!native_transport_idle())return false;
    profile_setup::Window window(shared_memory.bb_data.data,sizeof(shared_memory.bb_data.data));
    uint8_t record[profile_setup::bytes];
    // Live owner forces metrics for immediate mute/unmute; silent preview
    // and RF-CAL suppress them. Existing NC audio byte and checksum only.
    if(!profile_setup::encode_bytes(record,id,settings,0,7000000000LL,tone_metrics,!tone_metrics)||
       !window.publish(record,0))return false;
    baseband::spectrum_streaming_stop();
    if(!native_transport_idle()||!window.snapshot(record,profile_setup::acknowledged)||
       !profile_setup::accept_ack(record,id))return false;
    return window.clear_ack();
}
bool dispatch_controlled(controller_audio::Controller& controller,
    const neptun_ipc::IndicatorRequest& request,bool image_owned,uint16_t delay
#if !defined(NEPTUN_RF_CAL_ROLE)
    ,uint8_t kind=1,uint32_t source=0
#endif
    ){
    if(!image_owned || controller.state()!=session_gate::State::Ready ||
       !native_transport_idle())return false;
    if(!controller.submit(request)||

#if defined(NEPTUN_RF_CAL_ROLE)
       !rx_mailbox::publish(shared_memory.bb_data.data,controller.transaction_identity(),delay)
#else
       !rx_mailbox::publish_mode(shared_memory.bb_data.data,controller.transaction_identity(),delay,kind,source)
#endif
       )return false;
    neptun_ipc::shared_barrier();
    baseband::spectrum_streaming_start();
    if(!native_transport_idle()){
        controller.collect(false,{},0,0);
        return false;
    }
    return true;
}
}
#endif
