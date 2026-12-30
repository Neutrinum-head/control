// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ipc_payload.hpp"
#include "ipc_shared.hpp"
#include "ipc_session.hpp"
namespace neptun_ipc {
// One serialized dispatcher per endpoint; caller owns negotiated image/window.
// Doorbell and physical quiescence are external, not inferred from packet markers.
class IndicatorClient {
 SharedWindow& wire_;
 Session session_;
 IndicatorRequest request_{};
public:
 explicit IndicatorClient(SharedWindow& w):wire_(w){}
 IndicatorClient(const IndicatorClient&)=delete;
 IndicatorClient& operator=(const IndicatorClient&)=delete;
 bool open(uint64_t epoch){return session_.open(epoch);}
 Identity identity()const{return session_.identity();}
 State state()const{return session_.state();}
 bool submit(const IndicatorRequest& r){
  uint8_t p[36],slot[64];
  if(!pack_request(p,r)||!session_.begin(Kind::Indicator))return false;
  request_=r;
  if(encode(slot,64,Kind::Request,identity(),p,36)&&wire_.publish(Kind::Request,identity(),slot,64))return true;
  session_.fault();return false;
 }
 bool collect(bool transport_done,IndicatorResult& out,Status& status){
  if(!transport_done||state()!=State::Pending)return false;
  uint8_t c[32],slot[160],p[68];
  if(!wire_.snapshot(Kind::Completion,identity(),c,32)){session_.fault();return false;}
  const auto s=static_cast<Status>(c[24]);
  if(s==Status::Complete){
   IndicatorResult t{};
   if(!wire_.snapshot(Kind::Indicator,identity(),slot,160)){session_.fault();return false;}
   // The snapshot is validated and local. Session::finish remains independent.
   for(size_t i=0;i<sizeof p;++i)p[i]=slot[header_bytes+i];
   if(!unpack_result(p,request_,t)){session_.fault();return false;}
   if(!session_.finish(slot,160,c,32,status))return false;
   out=t;return true;
  }
  return session_.finish(nullptr,0,c,32,status);
 }
 bool close(bool quiet){return session_.close(quiet);}
};
class IndicatorProducer {
 SharedWindow& wire_;
 Identity id_{};
 IndicatorRequest request_{};
 State state_=State::Idle;
public:
 explicit IndicatorProducer(SharedWindow& w):wire_(w){}
 IndicatorProducer(const IndicatorProducer&)=delete;
 IndicatorProducer& operator=(const IndicatorProducer&)=delete;
 bool open(uint64_t epoch){
  if(state_!=State::Idle||!epoch||epoch<=id_.epoch)return false;
  id_={epoch,0};state_=State::Ready;return true;
 }
 bool accept(IndicatorRequest& out){
  if(state_!=State::Ready||id_.transaction==UINT32_MAX)return false;
  const Identity next{id_.epoch,id_.transaction+1};
  uint8_t slot[64],p[36];IndicatorRequest r{};
  if(!wire_.snapshot(Kind::Request,next,slot,64))return false;
  // Stable, validated local snapshot; no shared read or mutable alias.
  for(size_t i=0;i<sizeof p;++i)p[i]=slot[header_bytes+i];
  if(!unpack_request(p,r))return false;
  id_=next;request_=r;out=r;state_=State::Pending;return true;
 }
 // Must be called only after capture has retired callbacks and stopped publishing.
 // A failed physical ownership check produces sticky fault, not a success packet.
 bool complete(Status s,const IndicatorResult* value,bool quiet){
  if(state_!=State::Pending)return false;
  if(!quiet||!status_valid(uint8_t(s)))s=Status::Fault;
  if(s==Status::Complete){
   uint8_t p[68],slot[160];
   if(!value||value->profile!=request_.profile||value->channel!=request_.channel||
      !pack_result(p,*value)||!encode(slot,160,Kind::Indicator,id_,p,68)||
      !wire_.publish(Kind::Indicator,id_,slot,160))s=Status::Fault;
  }
  uint8_t p[4]={uint8_t(s),0,0,0},slot[32];
  const bool sent=encode(slot,32,Kind::Completion,id_,p,4)&&wire_.publish(Kind::Completion,id_,slot,32);
  state_=sent&&s!=Status::Fault?State::Ready:State::Fault;
  return sent&&s!=Status::Fault;
 }
 bool close(bool quiet){
  if(state_!=State::Ready||!quiet)return false;
  state_=State::Idle;return true;
 }
 State state()const{return state_;}
};
}
