// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "portapack_shared_memory.hpp"
#include "ipc_transaction.hpp"
namespace neptun_ipc {
static_assert(sizeof(SharedMemory)==6728,"PRALINE shared ABI");
static_assert(sizeof(shared_memory.bb_data.data)==512,"shared extent");
inline bool native_idle(){
 shared_barrier();
 return shared_memory.baseband_ready && shared_memory.baseband_message==nullptr &&
 !shared_memory.m4_panic_msg[0] && shared_memory.request_m4_performance_counter==0;
}
inline bool native_window_empty(){
 for(size_t i=256;i<512;++i)if(static_cast<volatile uint8_t*>(shared_memory.bb_data.data)[i])return false;
 return true;
}
// Caller proves exclusive image ownership before constructing/using either endpoint.
// Dispatcher must signal completion only after producer returns, not on doorbell receipt.
class NativeClient {
 SharedWindow wire_{shared_memory.bb_data.data,512};
 IndicatorClient client_{wire_};
public:
 bool open(uint64_t epoch,bool owned){return owned&&native_idle()&&native_window_empty()&&client_.open(epoch);}
 bool submit(const IndicatorRequest& request){return native_idle()&&client_.submit(request);}
 bool collect(IndicatorResult& out,Status& status){return client_.collect(native_idle(),out,status);}
 bool close(bool quiet){return quiet&&native_idle()&&client_.close(true);}
};
class NativeProducer {
 SharedWindow wire_{shared_memory.bb_data.data,512};
 IndicatorProducer producer_{wire_};
public:
 bool open(uint64_t epoch,bool owned){return owned&&native_window_empty()&&producer_.open(epoch);}
 bool accept(IndicatorRequest& r){return producer_.accept(r);}
 bool complete(Status s,const IndicatorResult* r,bool quiet){return producer_.complete(s,r,quiet);}
 bool close(bool quiet){return quiet&&producer_.close(true)&&wire_.clear_after_release(true);}
};
}
