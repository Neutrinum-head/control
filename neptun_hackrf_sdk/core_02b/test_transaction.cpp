// SPDX-License-Identifier: GPL-2.0-or-later
#include "ipc_transaction.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_ipc;
int main(){
 uint8_t mem[512]{};SharedWindow w(mem,512);
 IndicatorClient client(w);IndicatorProducer producer(w);
 IndicatorRequest request{1,2,100000000,101000000},got{};
 IndicatorResult result{1,2,1,10,1000,127,5,6,-100,-200,-300,0,440,1,1},out{};
 Status status=Status::Fault;
 assert(client.open(7)&&producer.open(7));
 for(unsigned i=0;i<1000;++i){
  assert(client.submit(request));assert(!client.submit(request));
  assert(producer.accept(got));assert(got.start_hz==request.start_hz);
  assert(!producer.accept(got));assert(!client.collect(false,out,status));
  result.sequence=i+1;
  assert(producer.complete(Status::Complete,&result,true));
  assert(!producer.accept(got));
  assert(client.collect(true,out,status)&&status==Status::Complete&&out.sequence==i+1);
  assert(!client.collect(true,out,status));
 }
 assert(client.submit(request)&&producer.accept(got));
 assert(producer.complete(Status::NoData,nullptr,true));
 assert(client.collect(true,out,status)&&status==Status::NoData&&out.sequence==1000);
 assert(client.submit(request)&&producer.accept(got));
 assert(!producer.complete(Status::Complete,&result,false));
 assert(!client.collect(true,out,status)&&client.state()==State::Fault&&producer.state()==State::Fault);
 assert(!client.close(true)&&!producer.close(true));
 uint8_t mem2[512]{};SharedWindow w2(mem2,512);
 IndicatorClient c2(w2);IndicatorProducer p2(w2);
 assert(c2.open(8)&&p2.open(8)&&c2.submit(request)&&p2.accept(got));
 assert(p2.complete(Status::Complete,&result,true));
 mem2[480+8]^=1;
 assert(!c2.collect(true,out,status)&&c2.state()==State::Fault);
 std::puts("CORE02B3_TRANSACTION_HOST_PASS cycles=1000");
}
