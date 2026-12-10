// SPDX-License-Identifier: GPL-2.0-or-later
#include "event_m4.hpp"
#include "baseband_processor.hpp"
#include "portapack_shared_memory.hpp"
#include "performance_counter.hpp"
#include "debug.hpp"
#include "ch.h"
#include "native_fft.hpp"
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "rx_lifecycle.hpp"
#include "rx_finite_f7.hpp"
#include "config_wire.hpp"
#include "target_dsp.hpp"
#include "channel_config.hpp"
#include "narrow_rx_target.hpp"
#include "neptun_core/trace_tools.hpp"
#include "plot_columns.hpp"
#pragma GCC push_options
#pragma GCC optimize ("Os")
#include "csv_view.hpp"
#include "csv_wire.hpp"
#include "csv_service.hpp"
#pragma GCC pop_options
#include <memory>
namespace {
static_assert(!CH_NO_IDLE_THREAD&&CH_DBG_THREADS_PROFILING,"idle profiling");
static_assert(sizeof(systime_t)==4&&sizeof(SharedMemory)==6728&&sizeof(shared_memory.bb_data.data)==512,"pinned ABI");
static_assert(8+sizeof(struct extctx)<=neptun_spectrum::offset,"panic overlap");
volatile bool active=false;
neptun_dsp::Block work{};
neptun_dsp::Power power{};
neptun_spectrum::Frame frame{};
neptun_rx::Lifecycle physical_lifecycle{neptun_rx::Restart::Qualified};
bool wire_owned=false;
neptun_target::Workspace target_work{};
alignas(4) uint8_t target_bins[2048]{};
neptun_config_wire::Request pending_request{};
uint32_t pending_id{0};
neptun_csv_wire::Service csv_service{};
// EventDispatcher owns both packets for the entire synchronous transaction.
// No ISR or DMA callback accesses this workspace. Fixed BSS, not stack/heap.
neptun_csv_wire::Packet csv_request_packet{},csv_response_packet{};
static_assert(sizeof(neptun_csv_wire::Packet)==136,"bounded CSV packet workspace");
}
extern "C" void __real_update_performance_counters();
extern "C" void __wrap_update_performance_counters(){
    // Release F6 has no synthetic/performance-counter mode. Keep the pinned
    // wrapper and stock mode-0 behavior; do not publish a laboratory frame.
    if(!active&&shared_memory.request_m4_performance_counter==0)
        __real_update_performance_counters();
}
class NeptunSpectrumProcessor final:public BasebandProcessor {
public:
    void execute(const buffer_c8_t&) override {}
    void on_message(const Message* const msg) override {
        // EventDispatcher owns capture/FFT and release; finite DMA may run
        // during FFT after the current IQ has been copied into work.
        if(msg->id==Message::ID::SpectrumStreamingConfig){
            const auto* request=static_cast<const SpectrumStreamingConfigMessage*>(msg);
            if(shared_memory.bb_data.data[neptun_csv_wire::tag]==neptun_csv_wire::discriminator){
                using namespace neptun_csv_wire;
                // Refuse malformed/stale commands without falling through into RF.
                if(request->mode!=SpectrumStreamingConfigMessage::Mode::Running||!wire_owned||
                   shared_memory.request_m4_performance_counter!=0||!physical_lifecycle.exit_allowed())return;
                active=false;
                if(!read(shared_memory.bb_data.data,csv_request_packet,false)||
                   !csv_service.execute(csv_request_packet,csv_response_packet))return;
                shared_memory.bb_data.data[tag]=0;
                neptun_spectrum::barrier();write(shared_memory.bb_data.data,csv_response_packet,true);
                return;
            }
            if(request->mode==SpectrumStreamingConfigMessage::Mode::Running &&
               wire_owned && shared_memory.request_m4_performance_counter==0){
                active=false; // Never publish a synthetic frame in a physical session.
                const uint32_t id=physical_lifecycle.session()+1u;
                if(!physical_lifecycle.start(id)){
                    neptun_config_wire::ring_diag_publish(shared_memory.bb_data.data,id,4);
                    neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
                    return;
                }
                neptun_config_wire::Request r{};
                if(!neptun_config_wire::read(shared_memory.bb_data.data,id,r)){
                    neptun_config_wire::ring_diag_publish(shared_memory.bb_data.data,id,4);
                    physical_lifecycle.fault(id);
                    neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
                    return;
                }
                if(!r.bulk||r.stream||r.reuse||pending_id){
                    neptun_config_wire::ring_diag_publish(shared_memory.bb_data.data,id,4);
                    physical_lifecycle.fault(id);
                    neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
                    return;
                }
                pending_request=r;pending_id=id;
                EventDispatcher::events_flag(EVT_MASK_SPECTRUM);
            }
            return;
        }
        if(msg->id!=Message::ID::UpdateSpectrum||!pending_id)return;
        const auto id=pending_id;const auto r=pending_request;pending_id=0;
        neptun_config_wire::Timing timing{};
        const auto started=chTimeNow();
        if(r.settle)chThdSleep(r.settle==1?MS2ST(2):MS2ST(20));
        const auto capture_start=chTimeNow();timing.settle=capture_start-started;
        neptun_rx::CaptureStatus result;
        if(r.narrow_shift){
            const neptun_f11::Plan p{neptun_f11::rx_rate/(2u<<r.narrow_shift),r.narrow_shift,neptun_config_wire::size(r)};
            const auto status=neptun_f11::target_narrow(target_work,p,r.window,r.blocks,target_bins,sizeof target_bins);
            using N=neptun_f11::RxStatus;using R=neptun_rx::CaptureStatus;
            result=status==N::Complete?R::Complete:status==N::NoData?R::NoData:status==N::DmaError?R::DmaError:R::OwnershipFault;
            frame.tick=chTimeNow();frame.fft_ticks=frame.tick-capture_start;
            timing.capture=frame.fft_ticks;
            if(!neptun_rx::quiet_after_capture())result=R::OwnershipFault;
        }else{
        result=neptun_rx::capture();
        timing.capture=chTimeNow()-capture_start;
        if(result==neptun_rx::CaptureStatus::Complete){
            const auto before=chTimeNow();const auto first_capture=timing.capture;
            if(!neptun_target::acquire(target_work,work,power,target_bins,r,[](unsigned n){
                const auto v=neptun_rx::samples[n];
                return neptun_dsp::Complex{v.real()/128.0f,v.imag()/128.0f};
            },neptun_dsp::native_transform,[&](){
                const auto start=chTimeNow();
                result=neptun_rx::capture_end();
                timing.capture+=chTimeNow()-start;
                return result==neptun_rx::CaptureStatus::Complete;
            },neptun_target::NoPrefetch{},neptun_target::NoProgress{},[&](bool more){
                if(!more)return true;
                // Same RF tune only. Raw samples are no longer needed by
                // the current FFT; arm exactly one finite descriptor.
                const auto start=chTimeNow();
                result=neptun_rx::capture_begin();
                timing.capture+=chTimeNow()-start;
                return result==neptun_rx::CaptureStatus::Complete;
            },[&](){
                if(!r.early)return true;
                // Last IQ load has completed and no more raw capture is
                // permitted for this request. M0 owns RETUNE, not M4.
                if(result!=neptun_rx::CaptureStatus::Complete||!neptun_rx::quiet_after_capture())return false;
                neptun_config_wire::session_status(shared_memory.bb_data.data,
                    neptun_config_wire::early_release_offset,id,neptun_rx_result::Status::Complete);
                shared_memory.application_queue.push(SpecAnCapturedMessage{neptun_config_wire::captured_generation,id});
                return true;
            })){
                if(neptun_rx::capture_pending()){
                    const auto drained=neptun_rx::capture_end();
                    if(drained==neptun_rx::CaptureStatus::OwnershipFault)result=drained;
                }
                if(result==neptun_rx::CaptureStatus::Complete)result=neptun_rx::CaptureStatus::OwnershipFault;
            }else if(neptun_rx::capture_pending()){
                // An unretired transfer is never publishable, even if drain succeeds.
                (void)neptun_rx::capture_end();
                result=neptun_rx::CaptureStatus::OwnershipFault;
            }else{
                frame.tick=chTimeNow();frame.fft_ticks=frame.tick-before;
                const auto extra=timing.capture-first_capture;
                timing.dsp=frame.fft_ticks>=extra?frame.fft_ticks-extra:0u;
            }
        }
        }
        if(result==neptun_rx::CaptureStatus::OwnershipFault||
           (result==neptun_rx::CaptureStatus::Complete&&!physical_lifecycle.ready(id))||
           !physical_lifecycle.stop(id)||!physical_lifecycle.confirm(id,{true,true,true,true})||
           !physical_lifecycle.release_allowed()){
            neptun_config_wire::ring_diag_publish(shared_memory.bb_data.data,id,neptun_rx::fault_reason?neptun_rx::fault_reason:(result==neptun_rx::CaptureStatus::OwnershipFault?5:4));
            physical_lifecycle.fault(id);
            neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
        }else{
            if(result==neptun_rx::CaptureStatus::Complete)
                neptun_config_wire::publish_bulk(shared_memory.bb_data.data,id,uint32_t(reinterpret_cast<uintptr_t>(target_bins)),
                    target_bins,neptun_config_wire::size(r),frame.tick,frame.fft_ticks);
            const auto status=result==neptun_rx::CaptureStatus::Complete?neptun_rx_result::Status::Complete:
                result==neptun_rx::CaptureStatus::NoData?neptun_rx_result::Status::NoData:neptun_rx_result::Status::DmaError;
            if(result==neptun_rx::CaptureStatus::Complete){timing.total=chTimeNow()-started;neptun_config_wire::timing_publish(shared_memory.bb_data.data,id,timing);}
            neptun_rx_result::publish(shared_memory.bb_data.data,id,status);
        }
        shared_memory.application_queue.push(SpecAnCapturedMessage{neptun_config_wire::bulk_generation,id});
    }
};
int main(){
    wire_owned=neptun_spectrum::empty(shared_memory.bb_data.data);
    active=wire_owned;
    neptun_spectrum::barrier();
    {
        EventDispatcher dispatcher{std::make_unique<NeptunSpectrumProcessor>()};
        dispatcher.run();
        active=false;neptun_spectrum::barrier();
    }
    if(wire_owned&&physical_lifecycle.exit_allowed()){
        neptun_rx_result::clear_owned(shared_memory.bb_data.data);
        shared_memory.clear_baseband_ready();
        neptun_spectrum::barrier();
    }
    return 0;
}
