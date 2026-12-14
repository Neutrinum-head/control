// SPDX-License-Identifier: GPL-2.0-or-later
#include "event_m4.hpp"
#include "baseband_processor.hpp"
#include "portapack_shared_memory.hpp"
#include "performance_counter.hpp"
#include "debug.hpp"
#include "ch.h"
#include <memory>
#include <new>
#include <type_traits>
// CI72 actual M4 image overflow: keep size policy local to the application
// translation unit. The stock SDK and other baseband images remain unchanged.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize ("Os")
#endif
#include "idle_cpu.hpp"
#include "native_fft.hpp"
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "rx_lifecycle.hpp"
#include "rx_bt_adapter.hpp"
#include "config_wire.hpp"
#include "windowed_spectrum.hpp"
#include "capture_bt.hpp"
#include "bt_wire.hpp"
#include "f12_target_bridge.hpp"
#include "f12_stream_native.hpp"
extern "C" {
neptun::f12::native::Mailbox f12_native_slot{};
}
namespace {
static_assert(!CH_NO_IDLE_THREAD&&CH_DBG_THREADS_PROFILING,"idle profiling");
static_assert(CH_FREQUENCY==1000,"PERF M4 tick frequency");
static_assert(sizeof(systime_t)==4&&sizeof(SharedMemory)==6728&&sizeof(shared_memory.bb_data.data)==512,"pinned ABI");
static_assert(8+sizeof(struct extctx)<=neptun_spectrum::offset,"panic overlap");
neptun_idle::CpuMeter cpu_meter{};
volatile bool active=false;
uint32_t last_request=0,last_stats=0,seq=0;
neptun_dsp::Block work{};
neptun_dsp::Power power{};
neptun_spectrum::Frame frame{};
neptun_rx::Lifecycle physical_lifecycle{neptun_rx::Restart::Qualified};
bool physical_attempted=false;
bool wire_owned=false;
// Exclusive to the serialized EventDispatcher capture path, never the ISR.
neptun::bt::BleSync bt_workspace{};
neptun_mod::Accumulator mod_workspace{};
neptun_mod::View mod_result{};
neptun::f12::target::CaptureSide f12_capture{f12_native_slot};
// Runtime is nonzero-initialized by default (CI72: 2408 file bytes in .data).
// Reserve exactly the same aligned RAM in BSS, construct once before dispatch.
using StreamRuntime=neptun::f12::stream::Runtime;
static_assert(std::is_trivially_destructible<StreamRuntime>::value,"static runtime lifetime");
alignas(StreamRuntime) static uint8_t stream_runtime_storage[sizeof(StreamRuntime)]{};
StreamRuntime* stream_runtime=nullptr;

}
extern "C" void __real_update_performance_counters();
extern "C" void __wrap_update_performance_counters(){
    if(!active){if(shared_memory.request_m4_performance_counter==0)__real_update_performance_counters();return;}
    if(!shared_memory.baseband_ready||shared_memory.request_m4_performance_counter!=1)return;
    const auto now=chTimeNow();
    if(now-last_request>=MS2ST(250)){
        last_request=now;
        EventDispatcher::events_flag_isr(EVT_MASK_SPECTRUM);
    }
    if(now-last_stats<MS2ST(1000))return;
    uint32_t idle=0,cpu=0;
    const auto* expected=reinterpret_cast<const Thread*>(_idle_thread_wa);
    if(!neptun_idle::sample(expected,chThdSelf(),rlist.r_queue.p_prev,IDLEPRIO,THD_STATE_CURRENT,THD_STATE_READY,idle))return;
    last_stats=now;
    if(!cpu_meter.sample(now,idle,cpu))return;
    shared_memory.m4_performance_counter=cpu;
    shared_memory.m4_stack_usage=static_cast<uint32_t>(get_free_stack_space());
    shared_memory.m4_heap_usage=chCoreStatus();
}
class NeptunSpectrumProcessor final:public BasebandProcessor {
    neptun_config_wire::Request pending_request_{};
    unsigned pending_scale_=0;
    uint32_t pending_id_=0,pending_capture_at_=0;
    // Sole serialized dispatcher owns both the command and its completion.
    // The queued event and the explicit completion barrier are interchangeable:
    // whichever runs first consumes the pending ID exactly once.
    void complete_request(){
        if(!pending_id_)return;
        const auto id=pending_id_;
        const auto r=pending_request_;
        const auto scale_mode=pending_scale_;
        pending_id_=0;
        auto result=neptun_rx::capture_end();
        const uint32_t capture_ticks=uint32_t(chTimeNow()-pending_capture_at_);
        uint32_t dsp_ticks=0;
        if(result==neptun_rx::CaptureStatus::OwnershipFault){
            f12_capture.fault();
            physical_lifecycle.fault(id);
            neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
            return;
        }
        if(result==neptun_rx::CaptureStatus::Complete){
            static_assert(neptun_rx::capture_samples==neptun::bt::raw_samples,"capture extent");
            const auto sample=[](unsigned n){
                const auto v=neptun_rx::samples[n];
                return neptun::bt::IQ8{v.real(),v.imag()};
            };
            const auto dsp_at=chTimeNow();
            if(!f12_capture.observe(id,r.shift!=0,result==neptun_rx::CaptureStatus::Complete)){
                physical_lifecycle.fault(id);
                neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
                return;
            }
            mod_workspace.reset();
            const auto measurement=r.shift?neptun::bt::capture_level_fpga(bt_workspace,sample,&mod_workspace,scale_mode,&f12_capture.observer()):neptun::bt::capture_level(bt_workspace,sample,&mod_workspace,scale_mode,&f12_capture.observer());
            mod_result={};
            if(!measurement.clipped)mod_workspace.finish(mod_result);
            mod_result.rails=measurement.rail_pairs;
            dsp_ticks=uint32_t(chTimeNow()-dsp_at);
            if(!physical_lifecycle.ready(id)||
               !neptun_bt_wire::publish_mod(shared_memory.bb_data.data,id,mod_result)||
               !neptun_bt_wire::publish(shared_memory.bb_data.data,
                   {id,measurement.hits,measurement.sum,measurement.peak,measurement.clipped,measurement.rf_peak,measurement.avg_q8,measurement.act_q8,measurement.valid_samples,measurement.power_sum})){
                physical_lifecycle.fault(id);
                neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
                return;
            }
            // Final legacy completion remains the publication gate on M0.
            if(!f12_capture.finish(id,measurement.clipped,measurement.valid_samples,
                                   result==neptun_rx::CaptureStatus::Complete)){
                physical_lifecycle.fault(id);
                neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
                return;
            }
        }else if(!f12_capture.no_data(id,result==neptun_rx::CaptureStatus::NoData||result==neptun_rx::CaptureStatus::DmaError)){
            physical_lifecycle.fault(id);
            neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
            return;
        }
        // capture_end() returns a non-fault result only after disarming and
        // retiring callbacks. No worker or subsequent publisher exists.
        if(!physical_lifecycle.stop(id)||
           !physical_lifecycle.confirm(id,{true,true,true,true})||
           !physical_lifecycle.release_allowed()){
            physical_lifecycle.fault(id);
            neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
            return;
        }
        const auto status=result==neptun_rx::CaptureStatus::Complete?neptun_rx_result::Status::Complete:
            (result==neptun_rx::CaptureStatus::NoData?neptun_rx_result::Status::NoData:
            neptun_rx_result::Status::DmaError);
        // Optional telemetry is sequenced before the existing final result.
        if(status==neptun_rx_result::Status::Complete)
            neptun_bt_wire::publish_perf(shared_memory.bb_data.data,id,{capture_ticks,dsp_ticks});
        // The committed result follows the frame and quiescence evidence.
        neptun_rx_result::publish(shared_memory.bb_data.data,id,status);
    }
public:
    void execute(const buffer_c8_t&) override {}
    void on_message(const Message* const msg) override {
        // All capture and DSP work is serialized by EventDispatcher (not ISR).
        if(msg->id==Message::ID::SpectrumStreamingConfig){
            const auto* request=static_cast<const SpectrumStreamingConfigMessage*>(msg);
            if(request->mode==SpectrumStreamingConfigMessage::Mode::Stopped){
                if(stream_runtime->session()){
                    const auto id=physical_lifecycle.session();
                    const bool ok=stream_runtime->stop()&&physical_lifecycle.stop(id)&&physical_lifecycle.confirm(id,{true,true,true,true})&&physical_lifecycle.release_allowed();
                    if(!ok)physical_lifecycle.fault(id);
                    const bool published=stream_runtime->publish(f12_native_slot);
                    neptun_rx_result::publish(shared_memory.bb_data.data,id,ok&&published?neptun_rx_result::Status::Complete:neptun_rx_result::Status::Fault);
                    return;
                }
                complete_request();
                return;
            }
            if(request->mode==SpectrumStreamingConfigMessage::Mode::Running &&
               wire_owned && shared_memory.request_m4_performance_counter==0){
                if(stream_runtime->session()){
                    stream_runtime->service();
                    if(!stream_runtime->publish(f12_native_slot))physical_lifecycle.fault(physical_lifecycle.session());
                    else neptun_bt_wire::publish_perf(shared_memory.bb_data.data,physical_lifecycle.session(),{stream_runtime->read_max(),stream_runtime->dsp_max()});
                    return;
                }
                if(pending_id_){
                    complete_request();
                    neptun_rx_result::publish(shared_memory.bb_data.data,physical_lifecycle.session(),neptun_rx_result::Status::Fault);
                    return;
                }
                physical_attempted=true;
                active=false; // Never publish a synthetic frame in a physical session.
                const bool previous_quiet=physical_lifecycle.exit_allowed();
                const uint32_t id=physical_lifecycle.session()+1u;
                if(!physical_lifecycle.start(id)){
                    neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
                    return;
                }
                neptun_config_wire::Request r{};
                if(!neptun_config_wire::read(shared_memory.bb_data.data,id,r)){
                    physical_lifecycle.fault(id);
                    neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
                    return;
                }
                // Reserved, explicit local laboratory stream command. It
                // never reaches the legacy finite request path.
                if(!r.window&&r.shift==1&&r.blocks==1&&r.page==1){
                    const bool prepared=previous_quiet&&f12_capture.close(previous_quiet);
                    const bool started=prepared&&stream_runtime->start(id);
                    const bool ok=started&&physical_lifecycle.ready(id);
                    // A failed native start may have an active fault session
                    // which STOP must retire before changing the lifecycle.
                    // All inconsistent/non-session cases remain fail-closed.
                    if(!ok&&(!stream_runtime->session()||started)){
                        if(started)stream_runtime->abort();
                        f12_capture.fault();physical_lifecycle.fault(id);
                    }
                    const bool published=stream_runtime->publish(f12_native_slot);
                    if(published)neptun_bt_wire::publish_perf(shared_memory.bb_data.data,id,{stream_runtime->read_max(),stream_runtime->dsp_max()});
                    if(!published||!ok)
                        neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
                    return;
                }
                unsigned scale_mode=0;
                if(r.window||r.shift>1||r.blocks!=1||r.page||!neptun_bt_wire::read_display(shared_memory.bb_data.data,id,scale_mode)){
                    physical_lifecycle.fault(id);
                    neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
                    return;
                }
                if(!f12_capture.begin(id,previous_quiet)){
                    physical_lifecycle.fault(id);
                    neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
                    return;
                }
                // Copy the validated command and arm before IPC acknowledgement.
                pending_request_=r;pending_scale_=scale_mode;
                pending_capture_at_=chTimeNow();
                if(neptun_rx::capture_begin()!=neptun_rx::CaptureStatus::Complete){
                    f12_capture.fault();
                    physical_lifecycle.fault(id);
                    neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
                    return;
                }
                pending_id_=id;
                // Queue bounded retirement independently of the M0 display.
                // Even a missing DMA IRQ reaches the existing timeout path.
                EventDispatcher::events_flag(EVT_MASK_SPECTRUM);
            }
            return;
        }
        if(physical_attempted){
            if(msg->id==Message::ID::UpdateSpectrum){if(stream_runtime->session())stream_runtime->service();else complete_request();}
            return;
        }
        if(msg->id!=Message::ID::UpdateSpectrum||!active||shared_memory.request_m4_performance_counter!=1)return;
        if(++seq==0)++seq;
        const auto before=chTimeNow();
        neptun_dsp::synthetic_spectrum(work,power,(seq&1u)==0);
        frame.fft_ticks=chTimeNow()-before;
        neptun_dsp::reduce(power,frame.bars);
        frame.seq=seq;frame.tick=chTimeNow();
        if(shared_memory.request_m4_performance_counter==1)neptun_spectrum::publish(shared_memory.bb_data.data,frame);
    }
};
int main(){
    stream_runtime=::new (static_cast<void*>(stream_runtime_storage)) StreamRuntime;
    wire_owned=neptun_spectrum::empty(shared_memory.bb_data.data);
    if(wire_owned&&!f12_capture.initialize(wire_owned))return 1;
    active=wire_owned;
    neptun_spectrum::barrier();
    {
        EventDispatcher dispatcher{std::make_unique<NeptunSpectrumProcessor>()};
        dispatcher.run();
        if(stream_runtime->session()){stream_runtime->stop();physical_lifecycle.fault(physical_lifecycle.session());}
        // Unexpected dispatcher exit cannot abandon an armed finite DMA.
        // Retire without publishing; no normal ready/lease clear on this fault.
        if(neptun_rx::capture_pending()){
            neptun_rx::capture_end();
            f12_capture.fault();
            physical_lifecycle.fault(physical_lifecycle.session());
        }
        active=false;neptun_spectrum::barrier();
    }
    if(wire_owned&&physical_lifecycle.exit_allowed()&&f12_capture.close(physical_lifecycle.exit_allowed())){
        neptun_rx_result::clear_owned(shared_memory.bb_data.data);
        shared_memory.clear_baseband_ready();
        neptun_spectrum::barrier();
    }
    return 0;
}
