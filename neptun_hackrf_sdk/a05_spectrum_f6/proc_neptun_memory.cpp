// SPDX-License-Identifier: GPL-2.0-or-later
#include "event_m4.hpp"
#include "baseband_processor.hpp"
#include "portapack_shared_memory.hpp"
#include "performance_counter.hpp"
#include "debug.hpp"
#include "ch.h"
#include "idle_cpu.hpp"
#include "native_fft.hpp"
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "rx_lifecycle.hpp"
#include "rx_m4_adapter.hpp"
#include "config_wire.hpp"
#include "windowed_spectrum.hpp"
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
neptun_idle::CpuMeter cpu_meter{};
volatile bool active=false;
uint32_t last_request=0,last_stats=0,seq=0;
neptun_dsp::Block work{};
neptun_dsp::Power power{};
neptun_spectrum::Frame frame{};
neptun_rx::Lifecycle physical_lifecycle{neptun_rx::Restart::Qualified};
bool physical_attempted=false;
bool wire_owned=false;
neptun_target::Workspace target_work{};
uint8_t target_bins[2048]{};
neptun_config_wire::Cursor pages{};
neptun_csv_wire::Service csv_service{};
// EventDispatcher owns both packets for the entire synchronous transaction.
// No ISR or DMA callback accesses this workspace. Fixed BSS, not stack/heap.
neptun_csv_wire::Packet csv_request_packet{},csv_response_packet{};
static_assert(sizeof(neptun_csv_wire::Packet)==136,"bounded CSV packet workspace");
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
                physical_attempted=true;active=false;
                if(!read(shared_memory.bb_data.data,csv_request_packet,false)||
                   !csv_service.execute(csv_request_packet,csv_response_packet))return;
                shared_memory.bb_data.data[tag]=0;
                neptun_spectrum::barrier();write(shared_memory.bb_data.data,csv_response_packet,true);
                return;
            }
            if(request->mode==SpectrumStreamingConfigMessage::Mode::Running &&
               wire_owned && shared_memory.request_m4_performance_counter==0){
                physical_attempted=true;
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
                auto result=neptun_rx::CaptureStatus::Complete;
                if(!r.page){
                    pages.clear();
                    result=neptun_rx::capture();
                    if(result==neptun_rx::CaptureStatus::Complete){
                        const auto before=chTimeNow();
                        if(!neptun_target::acquire(target_work,work,power,target_bins,r,[](unsigned n){
                            const auto v=neptun_rx::samples[n];
                            return neptun_dsp::Complex{v.real()/128.0f,v.imag()/128.0f};
                        },neptun_dsp::native_transform,[&](){result=neptun_rx::capture();return result==neptun_rx::CaptureStatus::Complete;})||!pages.begin(id,r)){
                            if(result==neptun_rx::CaptureStatus::Complete)result=neptun_rx::CaptureStatus::OwnershipFault;
                        }else{
                            frame.fft_ticks=chTimeNow()-before;
                            frame.tick=chTimeNow();
                        }
                    }
                }else if(!pages.take(id,r))result=neptun_rx::CaptureStatus::OwnershipFault;
                if(result==neptun_rx::CaptureStatus::OwnershipFault){
                    pages.clear();physical_lifecycle.fault(id);
                    neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
                    return;
                }
                if(result==neptun_rx::CaptureStatus::Complete){
                    if(!physical_lifecycle.ready(id)){
                        physical_lifecycle.fault(id);
                        neptun_rx_result::publish(shared_memory.bb_data.data,id,neptun_rx_result::Status::Fault);
                        return;
                    }
                    for(unsigned i=0;i<128;++i)frame.bars[i]=target_bins[unsigned(r.page)*128u+i];
                    frame.seq=id;
                    neptun_spectrum::publish(shared_memory.bb_data.data,frame);
                }
                // capture() returns a non-fault result only after disarming and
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
                // The committed result follows the frame and quiescence evidence.
                neptun_rx_result::publish(shared_memory.bb_data.data,id,status);
            }
            return;
        }
        if(physical_attempted)return;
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
