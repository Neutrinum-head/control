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
#include "rx_stream_f5.hpp"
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
                    neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
                    return;
                }
                neptun_config_wire::Request r{};
                if(!neptun_config_wire::read(shared_memory.bb_data.data,id,r)){
                    physical_lifecycle.fault(id);
                    neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
                    return;
                }
                if(!r.bulk||pending_id){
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
        const unsigned blocks=neptun_config_wire::stream_blocks(r);
        neptun_config_wire::StreamCursor cursor{blocks};
        unsigned base_slot=0;
        const bool reused=prefetched.take(id,r,base_slot);
        if(!reused&&r.settle)chThdSleep(r.settle==1?MS2ST(2):MS2ST(20));
        auto result=reused?neptun_rx::CaptureStatus::Complete:(blocks?neptun_rx::stream::capture(1):neptun_rx::capture());
        bool seen_grant=false,attempted=false,prefetch_started=false,prefetch_fault=false;
        uint32_t grant_tick=0;
        uint8_t flags=reused?1:0;
        // Opportunistic next-tile DMA: never wait for a grant inside DSP.
        // The other I/Q slot is immutable for the current FFT. All DMA must
        // be retired before publishing the current terminal result.
        auto progress=[&](){
            if(blocks!=1||attempted||id==UINT32_MAX)return;
            if(!neptun_config_wire::granted(shared_memory.bb_data.data,id))return;
            const auto now=chTimeNow();
            if(!seen_grant){seen_grant=true;grant_tick=now;return;}
            if(!neptun_config_wire::pretune_settled(now,grant_tick))return;
            attempted=true;
            prefetch_started=neptun_rx::stream::begin(1,base_slot^1u)==neptun_rx::CaptureStatus::Complete;
            prefetch_fault=!prefetch_started;
        };
        // Retune only after the last block has been acquired and retired.
        auto notify_captured=[&](){
            if(!cursor.more()&&result==neptun_rx::CaptureStatus::Complete)
                shared_memory.application_queue.push(SpecAnCapturedMessage{neptun_config_wire::captured_generation,id});
        };
        if(blocks&&result==neptun_rx::CaptureStatus::Complete)notify_captured();
        if(result==neptun_rx::CaptureStatus::Complete){
            const auto before=chTimeNow();
            if(!neptun_target::acquire(target_work,work,power,target_bins,r,[&](unsigned n){
                const auto v=blocks?neptun_rx::stream::block(base_slot^cursor.slot())[n]:neptun_rx::samples[n];
                return neptun_dsp::Complex{v.real()/128.0f,v.imag()/128.0f};
            },neptun_dsp::native_transform,[&](){
                if(blocks){
                    if(!cursor.advance())return false;
                    result=neptun_rx::stream::wait();
                    if(result!=neptun_rx::CaptureStatus::Complete)return false;
                    notify_captured();
                    return true;
                }
                result=neptun_rx::capture();return result==neptun_rx::CaptureStatus::Complete;
            },[&](unsigned){
                // The other slot is free: start DMA before processing this FFT.
                if(blocks&&cursor.more()){
                    result=neptun_rx::stream::begin(1,cursor.next_slot());
                    return result==neptun_rx::CaptureStatus::Complete;
                }
                return true;
            },progress)){
                // Even a DSP failure must retire any outstanding DMA first.
                if(neptun_rx::stream::in_flight)(void)neptun_rx::stream::wait();
                if(result==neptun_rx::CaptureStatus::Complete||neptun_rx::ownership_fault)
                    result=neptun_rx::CaptureStatus::OwnershipFault;
            }else{
                frame.fft_ticks=chTimeNow()-before;frame.tick=chTimeNow();
                if(prefetch_started){
                    const auto next=neptun_rx::stream::wait();
                    if(next==neptun_rx::CaptureStatus::Complete){
                        prefetched.save(id,r,base_slot^1u);flags|=2;
                    }else if(next==neptun_rx::CaptureStatus::OwnershipFault)prefetch_fault=true;
                }
                if(prefetch_fault)result=neptun_rx::CaptureStatus::OwnershipFault;
            }
        }
        if(result==neptun_rx::CaptureStatus::OwnershipFault||
           (result==neptun_rx::CaptureStatus::Complete&&!physical_lifecycle.ready(id))||
           !physical_lifecycle.stop(id)||!physical_lifecycle.confirm(id,{true,true,true,true})||
           !physical_lifecycle.release_allowed()){
            physical_lifecycle.fault(id);
            neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
        }else{
            if(result==neptun_rx::CaptureStatus::Complete)
                neptun_config_wire::publish_bulk(shared_memory.bb_data.data,id,uint32_t(reinterpret_cast<uintptr_t>(target_bins)),
                    target_bins,neptun_config_wire::size(r),frame.tick,frame.fft_ticks,flags);
            const auto status=result==neptun_rx::CaptureStatus::Complete?neptun_rx_result::Status::Complete:
                result==neptun_rx::CaptureStatus::NoData?neptun_rx_result::Status::NoData:neptun_rx_result::Status::DmaError;
            neptun_rx_result::publish(shared_memory.bb_data.data,id,status);
        }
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
    if(wire_owned&&physical_lifecycle.exit_allowed()){
        neptun_rx_result::clear_owned(shared_memory.bb_data.data);
        shared_memory.clear_baseband_ready();
        neptun_spectrum::barrier();
    }
    return 0;
}
