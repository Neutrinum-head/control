// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ipc_wire.hpp"
namespace neptun_ipc {
inline void shared_barrier(){
#if defined(__arm__) || defined(__thumb__)
 asm volatile("dmb" ::: "memory");
#else
 asm volatile("" ::: "memory");
#endif
}
inline size_t slot_offset(Kind k){
 return k==Kind::Request?request_offset:
 k==Kind::Completion?completion_offset:
 (k==Kind::Indicator||k==Kind::Spectrum)?result_offset:window_bytes;
}
// Caller must own negotiated IPC session, serialize access, and verify transport
// completion externally. No concurrent overwrite is permitted. No address binding.
class SharedWindow {
 volatile uint8_t* const base_;
 const size_t extent_;
 bool usable()const{return base_&&extent_==window_offset+window_bytes;}
public:
 SharedWindow(volatile uint8_t* base,size_t extent):base_(base),extent_(extent){}
 SharedWindow(const SharedWindow&)=delete;
 SharedWindow& operator=(const SharedWindow&)=delete;
 bool publish(Kind k,Identity id,const uint8_t* local,size_t n){
  if(!usable()||!validate(local,n,k,id))return false;
  auto p=base_+window_offset+slot_offset(k);
  p[0]=0;shared_barrier();
  for(size_t i=1;i<n;++i)p[i]=local[i];
  shared_barrier();p[0]=committed;shared_barrier();return true;
 }
 bool snapshot(Kind k,Identity id,uint8_t* local,size_t n)const{
  if(!usable()||!local||!slot_size(k)||n!=slot_size(k))return false;
  const auto p=base_+window_offset+slot_offset(k);
  if(p[0]!=committed)return false;
  shared_barrier();
  for(size_t i=0;i<n;++i)local[i]=p[i];
  shared_barrier();
  for(size_t i=0;i<n;++i)if(local[i]!=p[i])return false;
  shared_barrier();
  return p[0]==committed&&validate(local,n,k,id);
 }
 // Only when external lifecycle proves both parties quiescent.
 bool clear_after_release(bool quiet){
  if(!usable()||!quiet)return false;
  for(size_t i=0;i<window_bytes;++i)base_[window_offset+i]=0;
  shared_barrier();return true;
 }
};
}
