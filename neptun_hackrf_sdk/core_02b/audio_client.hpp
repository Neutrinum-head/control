// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "audio.hpp"
#include "baseband_api.hpp"
#include "mayhem_ipc_adapter.hpp"
namespace neptun_audio {
// Explicit lease: caller is the sole M0 audio owner, has a stopped entry
// state and knows the previous rate. Never infer ownership from IPC readiness.
// No change to user volume or navigation mute. Release restores stopped state.
class AudioClient {
 enum class State:uint8_t{Idle,Ready,Fault};
 State state_=State::Idle;
 audio::Rate restore_=audio::Rate::Hz_24000;
public:
 AudioClient()=default;
 AudioClient(const AudioClient&)=delete;
 AudioClient& operator=(const AudioClient&)=delete;
 bool acquire(audio::Rate prior_rate,bool exclusive_stopped){
  if(state_!=State::Idle||!exclusive_stopped)return false;
  if(prior_rate!=audio::Rate::Hz_12000&&prior_rate!=audio::Rate::Hz_24000&&prior_rate!=audio::Rate::Hz_48000)return false;
  restore_=prior_rate;
  audio::output::stop();
  audio::set_rate(audio::Rate::Hz_24000);
  audio::output::start();
  state_=State::Ready;return true;
 }
 bool clock_lease()const{return state_==State::Ready;}
 // Existing synchronous transport: the owning NIN1 handler must finish
 // its finite burst before returning. This checks transport, not an audio ACK.
 bool tone(uint32_t hz){
  if(state_!=State::Ready||hz<100||hz>4000)return false;
  if(!neptun_ipc::native_idle()){mute_fault();return false;}
  baseband::request_audio_beep(hz,24000,10);
  if(!neptun_ipc::native_idle()){mute_fault();return false;}
  return true;
 }
 // Caller must establish M4 TX release via a positive owner acknowledgement;
 // a null message pointer alone does not prove DMA or FIFO quiescence.
 bool release(bool tx_released){
  if(state_==State::Idle)return true;
  audio::output::stop();
  if(!tx_released){state_=State::Fault;return false;}
  audio::set_rate(restore_);
  state_=State::Idle;return true;
 }
 void mute_fault(){
  if(state_!=State::Idle){audio::output::stop();state_=State::Fault;}
 }
};
}
