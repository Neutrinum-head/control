// SPDX-License-Identifier: GPL-2.0-or-later
#include "audio_ack.hpp"
#include "ipc_transaction.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_ipc;
namespace a=neptun_indicator::audio_ack;
int main(){
    uint8_t shared[512]{};shared[0]=0x55;
    SharedWindow wire(shared,sizeof shared);IndicatorClient client(wire);IndicatorProducer producer(wire);
    assert(client.open(9)&&producer.open(9));
    IndicatorRequest request{1,2,99900000,100100000};
    assert(client.submit(request));auto id=client.identity();
    assert(!a::publish(shared,sizeof shared,id,900,true));
    IndicatorRequest got{};assert(producer.accept(got));
    IndicatorResult r{};r.profile=1;r.channel=2;r.sequence=1;r.ticks_per_second=1000;r.valid_mask=1;r.quality=1;r.unit=1;
    assert(producer.complete(Status::Complete,&r,true));
    Status status=Status::Fault;assert(client.collect(true,r,status));
    assert(!a::collect(shared,sizeof shared,id,900));
    assert(a::publish(shared,sizeof shared,id,900,true)&&a::collect(shared,sizeof shared,id,900));
    assert(!a::collect(shared,sizeof shared,id,901)&&!a::collect(shared,sizeof shared,{9,2},900));
    for(size_t i=0;i<a::size;++i){shared[256+i]^=1;assert(!a::collect(shared,sizeof shared,id,900));shared[256+i]^=1;}
    assert(shared[0]==0x55&&!a::publish(shared,sizeof shared,id,900,true));
    assert(client.submit(request)&&producer.accept(got));
    r.sequence=2;assert(producer.complete(Status::Complete,&r,true)&&client.collect(true,r,status));
    assert(a::publish(shared,sizeof shared,client.identity(),900,false));
    assert(!a::collect(shared,sizeof shared,client.identity(),900));
    assert(client.submit(request)&&producer.accept(got));
    id=client.identity();
    assert(producer.complete(Status::NoData,nullptr,true));
    assert(!a::publish(shared,sizeof shared,id,30,true,false));
    assert(a::publish(shared,sizeof shared,id,30,true,true));
    assert(client.collect(true,r,status)&&status==Status::NoData);
    assert(a::overload_count(shared,sizeof shared,id)==30);
    assert(!a::overload_count(shared,sizeof shared,{9,id.transaction+1}));
    assert(!a::collect(shared,sizeof shared,id,30));
    for(size_t i=0;i<a::size;++i){shared[256+i]^=1;assert(!a::overload_count(shared,sizeof shared,id));shared[256+i]^=1;}
    assert(client.submit(request)&&producer.accept(got));
    assert(!a::overload_count(shared,sizeof shared,client.identity()));
    r.sequence=3;assert(producer.complete(Status::Complete,&r,true)&&client.collect(true,r,status));
    assert(!a::publish(shared,sizeof shared,client.identity(),12,true,true));
    std::puts("A08_AUDIO_ACK_HOST_PASS");
}
