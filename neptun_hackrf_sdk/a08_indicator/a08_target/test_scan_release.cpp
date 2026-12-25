#include "scan_release.hpp"
#include "rx_mailbox.hpp"
#include "ipc_transaction.hpp"
#include <cassert>
#include <cstring>
#include <cstdio>
using namespace scan_release_probe;
int main(){
 constexpr w::Identity id{0x123456789abcdef0ULL,27};
 constexpr uint64_t channel=0x987654321ULL;
 uint8_t window[512]{};
 uint8_t p[32]{},completion[32]{},copy[32]{};
 w::SharedWindow core(window,sizeof window);
 unsigned checks=0;
 for(unsigned i=0;i<8;++i){assert(encode(p,id,channel,{bool(i&1),bool(i&2),bool(i&4)})==(i==7));++checks;}
 assert(check(p,id,channel));assert(!check(p,{id.epoch+1,id.transaction},channel));
 assert(!check(p,{id.epoch,id.transaction+1},channel));assert(!check(p,id,channel+1));
 c::publish(window+offset,p,bytes);
 assert(read(window,sizeof window,id,channel));assert(!read(window,511,id,channel));assert(!read(nullptr,512,id,channel));
 assert(!core.snapshot(w::Kind::Completion,id,copy,sizeof copy));
 for(unsigned bit=0;bit<256;++bit){
   uint8_t q[32];std::memcpy(q,p,32);q[bit/8]^=uint8_t(1u<<(bit%8));
   assert(!check(q,id,channel));++checks;
   if(bit<224){c::put32(q+28,c::checksum(q+1,27));assert(!check(q,id,channel));++checks;}
 }
 // CORE completion remains valid and independently checked after replacement.
 const uint8_t payload[4]{uint8_t(w::Status::Complete),0,0,0};
 assert(w::encode(completion,sizeof completion,w::Kind::Completion,id,payload,4));
 assert(core.publish(w::Kind::Completion,id,completion,sizeof completion));
 assert(core.snapshot(w::Kind::Completion,id,copy,sizeof copy));
 assert(!read(window,sizeof window,id,channel));++checks;
 // Partial/torn marker-last writes: marker zero is never interpreted as proof.
 for(unsigned i=0;i<32;++i){std::memset(window+offset,0,32);for(unsigned k=1;k<i;++k)window[offset+k]=p[k];assert(!read(window,sizeof window,id,channel));++checks;}
 // Neither legacy request nor completion can masquerade as early proof.
 window[offset]=0xb1;assert(!read(window,sizeof window,id,channel));++checks;
 // Actual pinned CORE transactions and versioned private mailbox admission.
 using namespace neptun_indicator;
 uint8_t buffer[512]{};
 for(unsigned i=0;i<256;++i)buffer[i]=uint8_t(i^0x5a);
 w::SharedWindow wire(buffer,sizeof buffer);w::IndicatorClient client(wire);w::IndicatorProducer producer(wire);
 assert(client.open(71)&&producer.open(71));
 for(unsigned i=0;i<100;++i){
   const w::IndicatorRequest req{1,2,100000000,110000000};
   assert(client.submit(req));const auto identity=client.identity();
   assert(!rx_mailbox::publish(buffer,identity,20,0,0,false,false,true));
   assert(!rx_mailbox::publish(buffer,identity,20,0,0,true,true,true));
   assert(!rx_mailbox::publish(buffer,identity,20,1,0,true,false,true));
   assert(rx_mailbox::publish(buffer,identity,20,0,0,true,false,true));
   uint16_t delay=0;uint8_t mode=99;uint32_t source=99;bool muted=false,solo=false,scan=false;
   assert(!rx_mailbox::read(buffer,identity,rx_mailbox::request,delay,mode,source,muted,&solo));
   assert(rx_mailbox::read(buffer,identity,rx_mailbox::request,delay,mode,source,muted,&solo,&scan));
   assert(delay==20&&!mode&&!source&&muted&&!solo&&scan);
   w::IndicatorRequest got{};assert(producer.accept(got));assert(got.channel==req.channel);
   assert(encode(p,identity,req.channel,{true,true,true}));
   c::publish(buffer+offset,p,bytes);
   assert(read(buffer,sizeof buffer,identity,req.channel));
   assert(!rx_mailbox::done_hint(buffer));
   assert(!wire.snapshot(w::Kind::Completion,identity,copy,sizeof copy));
   w::IndicatorResult result{};result.profile=1;result.channel=2;result.sequence=i+1;result.ticks_per_second=1000;result.valid_mask=1;result.quality=1;result.unit=1;
   assert(producer.complete(w::Status::Complete,&result,true));
   assert(!read(buffer,sizeof buffer,identity,req.channel));
   rf_diag::Stats raw{};raw.rate=20000000;raw.sum_power=2048;raw.peak_power=1;
   assert(rf_diag::publish(buffer,sizeof buffer,identity,raw));
   assert(rx_mailbox::done_hint(buffer));
   w::Status status=w::Status::Fault;w::IndicatorResult actual{};
   assert(client.collect(true,actual,status)&&status==w::Status::Complete&&actual.channel==2&&actual.sequence==i+1);
   for(unsigned k=0;k<256;++k)assert(buffer[k]==uint8_t(k^0x5a));
   ++checks;
 }
 std::printf("SCAN_RELEASE_PHASE_PROBE_PASS cases=%u\n",checks);
}
