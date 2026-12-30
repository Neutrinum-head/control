#include "ipc_transaction.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_ipc;
static constexpr IndicatorRequest req{1,2,100000000,101000000};
static constexpr IndicatorResult value{1,2,1,10,1000,127,5,6,-100,-200,-300,0,440,1,1};
static void mutate(uint8_t* p,unsigned n,unsigned byte,unsigned bit,bool resign){
 p[byte]^=uint8_t(1u<<bit);
 if(resign)put32(p+n-4,checksum(p+1,n-5));
}
int main(){
 unsigned cases=0;
 for(unsigned area=0;area<3;++area){
  const unsigned n=area==0?request_bytes:area==1?result_bytes:completion_bytes;
  const unsigned start=window_offset+(area==0?request_offset:area==1?result_offset:completion_offset);
  for(unsigned byte=0;byte<n;++byte)for(unsigned bit=0;bit<8;++bit)for(unsigned r=0;r<2;++r){
   uint8_t mem[512]{};SharedWindow w(mem,512);
   IndicatorClient c(w);IndicatorProducer p(w);
   IndicatorRequest got{};
   IndicatorResult out{};
   Status status=Status::Fault;
   assert(c.open(7)&&p.open(7)&&c.submit(req));
   bool ok=false;
   if(area==0){
    mutate(mem+start,n,byte,bit,r);
    ok=p.accept(got);
    std::printf("%u %u %u %u %d %u %llu %llu %llu %llu\n",area,byte,bit,r,ok,unsigned(p.state()),
      (unsigned long long)got.profile,(unsigned long long)got.channel,
      (unsigned long long)got.start_hz,(unsigned long long)got.stop_hz);
   }else{
    assert(p.accept(got)&&p.complete(Status::Complete,&value,true));
    mutate(mem+start,n,byte,bit,r);
    ok=c.collect(true,out,status);
    std::printf("%u %u %u %u %d %u %u %llu %llu %llu %llu %u %u %u %u %d %d %d %d %u %u %u\n",
      area,byte,bit,r,ok,unsigned(c.state()),unsigned(status),(unsigned long long)out.profile,
      (unsigned long long)out.channel,(unsigned long long)out.sequence,(unsigned long long)out.end_ticks,
      out.ticks_per_second,out.valid_mask,out.primary_count,out.secondary_count,
      out.primary_db10,out.secondary_db10,out.absolute_db10,out.comparison_db10,
      out.tone_hz,out.quality,out.unit);
   }
   ++cases;
  }
 }
 std::printf("equivalence cases=%u\n",cases);
}
