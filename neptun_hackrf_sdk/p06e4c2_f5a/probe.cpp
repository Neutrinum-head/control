#include "trace_wire.hpp"
#include "portapack_shared_memory.hpp"
#include "ch.h"
using namespace neptun_trace;
static_assert(sizeof(SharedMemory)==6728,"baseline size");
static_assert(alignof(SharedMemory)==8,"baseline alignment");
static_assert(offsetof(SharedMemory,bb_data)==4200,"baseline bb_data offset");
static_assert(sizeof(((SharedMemory*)nullptr)->bb_data.data)==capacity,"byte array size");
static_assert(8+sizeof(struct extctx)<=offset,"panic context overlaps trace");
static_assert(offsetof(SharedMemory,bb_data)+capacity<=offsetof(SharedMemory,baseband_ready),"trace outside bb_data");
extern "C" __attribute__((used,section(".neptun_trace_abi"))) const uint32_t trace_abi[]={
    sizeof(SharedMemory),alignof(SharedMemory),offsetof(SharedMemory,bb_data),
    sizeof(((SharedMemory*)nullptr)->bb_data.data),sizeof(struct extctx),
    offset,slot_size,slots,capacity,offsetof(SharedMemory,baseband_ready)
};
extern "C" __attribute__((used,noinline)) bool trace_probe_publish(unsigned slot,const Record& r){
    return publish(shared_memory.bb_data.data,slot,r);
}
extern "C" __attribute__((used,noinline)) bool trace_probe_read(unsigned slot,Record& r){
    return read(shared_memory.bb_data.data,slot,r);
}
