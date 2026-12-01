// SPDX-License-Identifier: GPL-2.0-or-later
#include "event_m4.hpp"
#include "baseband_processor.hpp"
#include "portapack_shared_memory.hpp"
#include "performance_counter.hpp"
#include "debug.hpp"
#include "ch.h"
#include "producer.hpp"
#include "idle_cpu.hpp"
#include <memory>
// Use the native declaration in ch.h; do not redeclare its linkage.
namespace {
static_assert(!CH_NO_IDLE_THREAD && CH_DBG_THREADS_PROFILING,"F6 static idle with profiling");
static_assert(sizeof(systime_t)==4,"F6 tick width");
static_assert(sizeof(SharedMemory)==6728,"F5A layout");
static_assert(sizeof(shared_memory.bb_data.data)==512,"F5A buffer");
static_assert(8+sizeof(struct extctx)<=256,"panic overlap");
neptun_idle::CpuMeter cpu_meter{};
struct Hardware {
    uint32_t now(){return chTimeNow();}
    uint32_t period(){return MS2ST(1000);}
    uint32_t mode(){return shared_memory.request_m4_performance_counter;}
    uint32_t ready(){return shared_memory.baseband_ready?1u:0u;}
    // Called under the SysTick scheduler lock. Compare both scheduler
    // candidates with the pinned kernel's static TCB before reading.
    bool idle(uint32_t& out){
        const auto* expected=reinterpret_cast<const Thread*>(_idle_thread_wa);
        return neptun_idle::sample(expected,chThdSelf(),rlist.r_queue.p_prev,
                                   IDLEPRIO,THD_STATE_CURRENT,THD_STATE_READY,out);
    }
    bool cpu(uint32_t idle_ticks,uint32_t& out){return cpu_meter.sample(now(),idle_ticks,out);}
    uint32_t stack(){return static_cast<uint32_t>(get_free_stack_space());}
    uint32_t core(){return chCoreStatus();}
    void store(uint32_t c,uint32_t s,uint32_t h){
        shared_memory.m4_performance_counter=c;
        shared_memory.m4_stack_usage=s;
        shared_memory.m4_heap_usage=h;
    }
    void zero_cpu(){shared_memory.m4_performance_counter=0;}
    void emit(unsigned s,const neptun_trace::Record& r){neptun_trace::publish(shared_memory.bb_data.data,s,r);}
};
neptun_producer::Producer producer{};
volatile bool trace_active=false;
}
extern "C" void __real_update_performance_counters();
extern "C" void __wrap_update_performance_counters(){
    if(!trace_active){__real_update_performance_counters();return;}
    Hardware io;producer.tick(io);
}
class NeptunMemoryProcessor final : public BasebandProcessor {
public:
    void execute(const buffer_c8_t&) override {}
};
int main(){
    // No M0 writes and no clear of a possibly owned buffer. A dirty channel fails closed.
    if(neptun_producer::empty(shared_memory.bb_data.data)){
        Hardware io;
        producer.mark(io,0,io.now(),io.mode(),io.ready(),io.period(),0,0);
        neptun_trace::barrier();trace_active=true;
    }
    EventDispatcher dispatcher{std::make_unique<NeptunMemoryProcessor>()};
    dispatcher.run();
    trace_active=false;neptun_trace::barrier();
    return 0;
}
