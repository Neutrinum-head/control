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
#include "rx_m4_adapter.hpp"
#include "rx_ring_f5_f4.hpp"
#include "scan_session_f5_f3.hpp"
#include "config_wire.hpp"
#include "target_dsp.hpp"
#include "channel_config.hpp"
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
neptun_config_wire::Prefetch prefetched{};
neptun_scan::Scheduler scan{};
bool ring_session=false;
uint32_t last_request=0;
using Capture=neptun_rx::CaptureStatus;
using RxStatus=neptun_rx_result::Status;
static Capture ring_grab(neptun_scan::Token& t,unsigned count,unsigned timeout=10){
    neptun_scan::Token copy{};
    if(!scan.begin_copy(copy))return Capture::OwnershipFault;
    const auto rc=neptun_rx::ring::copy(neptun_rx::stream::block(copy.slot),count,timeout);
    if(!scan.finish_copy(copy,rc==Capture::Complete))return Capture::OwnershipFault;
    if(rc==Capture::Complete)t=copy;
    return rc;
}
static void publish_status(uint32_t id,RxStatus st){
    if(ring_session){
        if(st!=RxStatus::Complete)neptun_config_wire::ring_diag_publish(shared_memory.bb_data.data,id,neptun_rx::ring::diagnostic);
        neptun_config_wire::session_status(shared_memory.bb_data.data,neptun_config_wire::tile_status_offset,id,st);
    }
    else neptun_rx_result::publish(shared_memory.bb_data.data,id,st);
}
static bool stop_ring(){
    // This handler is only entered after the current deferred DSP call
    // returned. No producer copy, DSP or publisher runs in parallel here.
    const bool drained=scan.stop(scan.epoch);
    const bool quiet=neptun_rx::ring::stop();
    prefetched.id=0;
    if(!drained||!quiet||!scan.confirm_stop(scan.epoch,{quiet,quiet,quiet,true,true}))return false;
    ring_session=false;return true;
}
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
        // All capture and FFT work is serialized by EventDispatcher (not ISR).
        if(msg->id==Message::ID::SpectrumStreamingConfig){
            const auto* request=static_cast<const SpectrumStreamingConfigMessage*>(msg);
            if(request->mode==SpectrumStreamingConfigMessage::Mode::Stopped){
                if(ring_session&&!pending_id&&wire_owned){
                    const auto st=stop_ring()?RxStatus::Complete:RxStatus::Fault;
                    neptun_config_wire::session_status(shared_memory.bb_data.data,neptun_config_wire::stop_ack_offset,last_request,st);
                }
                return;
            }
            if(shared_memory.bb_data.data[neptun_csv_wire::tag]==neptun_csv_wire::discriminator){
                using namespace neptun_csv_wire;
                // Refuse malformed/stale commands without falling through into RF.
                if(request->mode!=SpectrumStreamingConfigMessage::Mode::Running||!wire_owned||
                   shared_memory.request_m4_performance_counter!=0||ring_session||!physical_lifecycle.exit_allowed())return;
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
                const uint32_t id=last_request+1u;
                neptun_config_wire::Request r{};
                if(!id||!neptun_config_wire::read(shared_memory.bb_data.data,id,r)||!r.bulk||pending_id){
                    publish_status(id,RxStatus::Fault);return;
                }
                if((ring_session&&!r.stream)||(!r.stream&&!physical_lifecycle.start(id))){
                    publish_status(id,RxStatus::Fault);return;
                }
                if(r.stream&&!ring_session){
                    ring_session=true;
                    if(!physical_lifecycle.exit_allowed()||!scan.start(id)){
                        publish_status(id,RxStatus::Fault);return;
                    }
                }
                last_request=id;
                pending_request=r;pending_id=id;
                EventDispatcher::events_flag(EVT_MASK_SPECTRUM);
            }
            return;
        }
        if(msg->id!=Message::ID::UpdateSpectrum||!pending_id)return;
        const auto id=pending_id;const auto r=pending_request;pending_id=0;
        const unsigned blocks=neptun_config_wire::stream_blocks(r);
        const unsigned tail=neptun_config_wire::stream_tail_samples(r);
        neptun_scan::Token current{};
        bool held=false,attempted=false,seen_grant=false,prefetch_fault=false;
        uint32_t grant_tick=0;
        unsigned slot=0;
        uint8_t flags=0;
        Capture result=Capture::Complete;
        if(blocks){
            if(!neptun_rx::ring::running)result=neptun_rx::ring::start();
            if(scan.result_seq&&!scan.acknowledge(scan.epoch,scan.result_seq))result=Capture::OwnershipFault;
            const bool had_cache=prefetched.id!=0;
            const bool reused=prefetched.take(id,r,slot);
            if(result==Capture::Complete&&had_cache&&!reused&&!scan.discard_prefetch(scan.dsp_seq))result=Capture::OwnershipFault;
            if(result==Capture::Complete&&reused){
                if(!scan.take_dsp(current)||current.slot!=slot)result=Capture::OwnershipFault;
                else{held=true;flags=1;}
            }else if(result==Capture::Complete){
                if(r.settle)chThdSleep(r.settle==1?MS2ST(2):MS2ST(20));
                if(!scan.arm(scan.epoch,scan.next_seq,blocks))result=Capture::OwnershipFault;
                else if((result=ring_grab(current,tail))==Capture::Complete){
                    held=scan.take_dsp(current);if(!held)result=Capture::OwnershipFault;
                }
            }
        }else{
            if(r.settle)chThdSleep(r.settle==1?MS2ST(2):MS2ST(20));
            result=neptun_rx::capture();
        }
        auto notify_captured=[&](){
            if(blocks&&held&&scan.captured_seq==current.seq&&result==Capture::Complete)
                shared_memory.application_queue.push(SpecAnCapturedMessage{neptun_config_wire::captured_generation,id});
        };
        notify_captured();
        auto release_dsp=[&](){
            if(!held)return false;
            held=false;return scan.finish_dsp(current,true);
        };
        // DMA keeps writing raw ring even when the DSP owner is busy.
        // Next-tile copy is opportunistic, after explicit verified RETUNE.
        auto progress=[&](){
            if(blocks!=1||!held||attempted||id==UINT32_MAX)return;
            if(!neptun_config_wire::granted(shared_memory.bb_data.data,id))return;
            const auto now=chTimeNow();
            if(!seen_grant){seen_grant=true;grant_tick=now;return;}
            if(!neptun_config_wire::pretune_settled(now,grant_tick))return;
            attempted=true;
            if(!scan.arm(scan.epoch,scan.next_seq,1)){prefetch_fault=true;return;}
            neptun_scan::Token next{};
            const auto rc=ring_grab(next,tail,1);
            if(rc==Capture::Complete){prefetched.save(id,r,next.slot);flags|=2;}
            else{
                // Current DSP is still owned. Cancel an empty speculative
                // capture without touching the current immutable slot.
                if(!scan.cancel_empty(scan.next_seq)||rc==Capture::OwnershipFault||rc==Capture::DmaError)
                    prefetch_fault=true;
            }
        };
        if(result==Capture::Complete){
            const auto before=chTimeNow();
            if(!neptun_target::acquire(target_work,work,power,target_bins,r,[&](unsigned n){
                const auto v=blocks?neptun_rx::stream::block(current.slot)[n]:neptun_rx::samples[n];
                return neptun_dsp::Complex{v.real()/128.0f,v.imag()/128.0f};
            },neptun_dsp::native_transform,[&](){
                if(blocks){
                    if(!release_dsp()){result=Capture::OwnershipFault;return false;}
                    result=ring_grab(current,tail);
                    if(result!=Capture::Complete)return false;
                    held=scan.take_dsp(current);
                    if(!held){result=Capture::OwnershipFault;return false;}
                    notify_captured();return true;
                }
                result=neptun_rx::capture();return result==Capture::Complete;
            },neptun_target::NoPrefetch{},progress)){
                if(held){held=false;(void)scan.finish_dsp(current,false);}
                if(result==Capture::Complete||neptun_rx::ownership_fault)result=Capture::OwnershipFault;
            }else{
                frame.fft_ticks=chTimeNow()-before;frame.tick=chTimeNow();
                if(blocks&&(!release_dsp()||!scan.result_seq||prefetch_fault))result=Capture::OwnershipFault;
            }
        }
        if(ring_session){
            if(result==Capture::OwnershipFault)(void)neptun_rx::ring::stop();
        }else if(result==Capture::OwnershipFault||
           (result==Capture::Complete&&!physical_lifecycle.ready(id))||
           !physical_lifecycle.stop(id)||!physical_lifecycle.confirm(id,{true,true,true,true})||
           !physical_lifecycle.release_allowed()){
            physical_lifecycle.fault(id);result=Capture::OwnershipFault;
        }
        if(result==Capture::Complete)
            neptun_config_wire::publish_bulk(shared_memory.bb_data.data,id,uint32_t(reinterpret_cast<uintptr_t>(target_bins)),
                target_bins,neptun_config_wire::size(r),frame.tick,frame.fft_ticks,flags);
        const auto status=result==Capture::Complete?RxStatus::Complete:
            result==Capture::NoData?RxStatus::NoData:result==Capture::DmaError?RxStatus::DmaError:RxStatus::Fault;
        publish_status(id,status);
        // Queue contention is recoverable; avoid falling back to a full LCD frame
        // for a transient failure. The result is already immutable and published.
        for(unsigned tries=0;tries<3;++tries){
            if(shared_memory.application_queue.push(SpecAnCapturedMessage{neptun_config_wire::bulk_generation,id}))break;
            chThdSleep(1);
        }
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
    if(ring_session)(void)neptun_rx::ring::stop();
    if(wire_owned&&!ring_session&&physical_lifecycle.exit_allowed()){
        neptun_rx_result::clear_owned(shared_memory.bb_data.data);
        shared_memory.clear_baseband_ready();
        neptun_spectrum::barrier();
    }
    return 0;
}
