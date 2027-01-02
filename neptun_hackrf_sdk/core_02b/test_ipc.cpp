// SPDX-License-Identifier: GPL-2.0-or-later
#include "ipc_session.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace neptun_ipc;
int main(){
 unsigned checks=0;
 uint8_t slot[160]{},payload[132]{},decoded[132]{};
 const Identity id{0x123456789abcdef0ULL,42};
 for(Kind k:{Kind::Request,Kind::Indicator,Kind::Spectrum,Kind::Completion}){
  const auto n=slot_size(k),p=payload_size(k);
  for(size_t i=0;i<p;++i)payload[i]=uint8_t(i*17);
  if(k==Kind::Completion){payload[0]=1;payload[1]=payload[2]=payload[3]=0;}
  assert(encode(slot,n,k,id,payload,p));++checks;
  assert(decode(slot,n,k,id,decoded,p));++checks;
  for(size_t i=0;i<p;++i){assert(decoded[i]==payload[i]);++checks;}
  for(size_t i=0;i<n;++i){
   for(unsigned bit=0;bit<8;++bit){
    slot[i]^=uint8_t(1u<<bit);
    assert(!validate(slot,n,k,id));++checks;
    slot[i]^=uint8_t(1u<<bit);
   }
  }
  for(size_t i=0;i<n;++i){assert(!validate(slot,i,k,id));++checks;}
  assert(!validate(slot,n,k,{id.epoch,id.transaction+1}));++checks;
  assert(!validate(slot,n,k,{id.epoch+1,id.transaction}));++checks;
  assert(!encode(slot,n,k,{0,1},payload,p));++checks;
  assert(!encode(slot,n,k,{1,0},payload,p));++checks;
  assert(!encode(nullptr,n,k,id,payload,p));++checks;
  assert(!decode(slot,n,k,id,decoded,p-1));++checks;
 }
 Session s;uint8_t c[32]{},cp[4]={1,0,0,0};Status status=Status::Fault;
 assert(!s.begin(Kind::Indicator));++checks;
 assert(s.open(1));++checks;
 assert(s.begin(Kind::Indicator));++checks;
 assert(!s.begin(Kind::Spectrum));++checks;
 assert(!s.close(true));++checks;
 assert(encode(slot,160,Kind::Indicator,s.identity(),payload,68));++checks;
 assert(encode(c,32,Kind::Completion,s.identity(),cp,4));++checks;
 assert(s.finish(slot,160,c,32,status)&&status==Status::Complete);++checks;
 assert(!s.finish(slot,160,c,32,status));++checks;
 assert(s.begin(Kind::Indicator));++checks;
 assert(!s.finish(slot,160,c,32,status)&&s.state()==State::Fault);++checks;
 assert(!s.close(true));++checks;
 Session t;assert(t.open(2));++checks;assert(t.begin(Kind::Spectrum));++checks;
 cp[0]=2;assert(encode(c,32,Kind::Completion,t.identity(),cp,4));++checks;
 assert(t.finish(nullptr,0,c,32,status)&&status==Status::NoData);++checks;
 assert(!t.close(false));++checks;assert(t.close(true));++checks;
 assert(!t.open(2));++checks;assert(t.open(3));++checks;
 assert(t.begin(Kind::Spectrum));++checks;cp[0]=4;
 assert(encode(c,32,Kind::Completion,t.identity(),cp,4));++checks;
 assert(!t.finish(nullptr,0,c,32,status)&&t.state()==State::Fault);++checks;
 std::printf("CORE02B_HOST_PASS checks=%u\n",checks);
}
