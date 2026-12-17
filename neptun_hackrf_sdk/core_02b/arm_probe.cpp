// SPDX-License-Identifier: GPL-2.0-or-later
#include "ipc_payload.hpp"
#include "ipc_shared.hpp"
using namespace neptun_ipc;
bool core02b_publish(volatile uint8_t* mem,Identity id,const IndicatorRequest& request){
 uint8_t payload[36],slot[64];
 SharedWindow w(mem,512);
 return pack_request(payload,request)&&encode(slot,64,Kind::Request,id,payload,36)&&w.publish(Kind::Request,id,slot,64);
}
bool core02b_read(volatile uint8_t* mem,Identity id,const IndicatorRequest& request,IndicatorResult& result){
 uint8_t payload[68],slot[160];
 SharedWindow w(mem,512);
 return w.snapshot(Kind::Indicator,id,slot,160)&&decode(slot,160,Kind::Indicator,id,payload,68)&&unpack_result(payload,request,result);
}

// Instantiate both endpoints with the same target compiler and flags.
// External dispatcher owns transport_done and physical quiescence.
#include "ipc_transaction.hpp"
bool core02b_submit(IndicatorClient& client,const IndicatorRequest& request){
 return client.submit(request);
}
bool core02b_accept(IndicatorProducer& producer,IndicatorRequest& request){
 return producer.accept(request);
}
bool core02b_complete(IndicatorProducer& producer,Status status,const IndicatorResult* value,bool quiet){
 return producer.complete(status,value,quiet);
}
bool core02b_collect(IndicatorClient& client,bool done,IndicatorResult& result,Status& status){
 return client.collect(done,result,status);
}
