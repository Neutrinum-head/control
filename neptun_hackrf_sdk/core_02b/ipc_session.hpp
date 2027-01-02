// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ipc_wire.hpp"
namespace neptun_ipc {
enum class State:uint8_t { Idle, Ready, Pending, Fault };
class Session {
 State state_=State::Idle;
 Identity id_{};
 Kind expected_=Kind::Indicator;
public:
 State state() const{return state_;}
 Identity identity() const{return id_;}
 bool open(uint64_t epoch){
  if(state_!=State::Idle||!epoch||epoch<=id_.epoch)return false;
  id_={epoch,0};state_=State::Ready;return true;
 }
 bool begin(Kind expected){
  if(state_!=State::Ready||(expected!=Kind::Indicator&&expected!=Kind::Spectrum))return false;
  if(id_.transaction==UINT32_MAX){state_=State::Fault;return false;}
  ++id_.transaction;expected_=expected;state_=State::Pending;return true;
 }
 // Caller supplies stable local snapshots, only after verified transport completion.
 // A packet is not evidence of physical peripheral quiescence.
 bool finish(const uint8_t* result,size_t rn,const uint8_t* completion,size_t cn,Status& status){
  if(state_!=State::Pending)return false;
  if(!validate(completion,cn,Kind::Completion,id_)){state_=State::Fault;return false;}
  const auto s=static_cast<Status>(completion[header_bytes]);
  if(s==Status::Fault){state_=State::Fault;status=s;return false;}
  if(s==Status::Complete&&!validate(result,rn,expected_,id_)){state_=State::Fault;return false;}
  status=s;state_=State::Ready;return true;
 }
 bool close(bool externally_verified_quiet){
  if(state_!=State::Ready||!externally_verified_quiet)return false;
  state_=State::Idle;return true;
 }
 void fault(){state_=State::Fault;}
};
}
