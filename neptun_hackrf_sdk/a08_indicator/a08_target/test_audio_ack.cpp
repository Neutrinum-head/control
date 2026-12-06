// SPDX-License-Identifier: GPL-2.0-or-later
#include "audio_ack.hpp"
#include "rf_diag.hpp"
#include "gain_reset.hpp"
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
    namespace d=neptun_indicator::rf_diag;
    d::Stats raw{-2048,4096,20480,100,0,10000000,1,2}, got_diag{};
    id=client.identity();
    assert(d::publish(shared,sizeof shared,id,raw)&&d::collect(shared,sizeof shared,id,got_diag));
    assert(got_diag.sum_i==raw.sum_i&&got_diag.sum_q==raw.sum_q&&got_diag.sum_power==raw.sum_power&&got_diag.rate==raw.rate&&got_diag.capture_ms==1&&got_diag.dsp_ms==2);
    assert(!d::collect(shared,sizeof shared,{id.epoch,id.transaction+1},got_diag));
    for(size_t i=0;i<64;++i){shared[256+i]^=1;assert(!d::collect(shared,sizeof shared,id,got_diag));shared[256+i]^=1;}
    assert(client.submit(request)&&producer.accept(got));
    assert(!d::collect(shared,sizeof shared,client.identity(),got_diag));
    assert(producer.complete(Status::NoData,nullptr,true)&&client.collect(true,r,status));
    raw.rails=2049;assert(!d::publish(shared,sizeof shared,client.identity(),raw));
    raw.rails=1;assert(d::publish(shared,sizeof shared,client.identity(),raw));
    assert(d::collect(shared,sizeof shared,client.identity(),got_diag)&&got_diag.rails==1);
    // ND may retire the request before M0 collects the result or emits audio.
    assert(!a::tone_ready(shared,sizeof shared,client.identity()));
    assert(client.submit(request)&&producer.accept(got));
    id=client.identity();r.sequence=4;assert(producer.complete(Status::Complete,&r,true));
    raw.rails=0;assert(d::publish(shared,sizeof shared,id,raw));
    assert(d::collect(shared,sizeof shared,id,got_diag)&&a::tone_ready(shared,sizeof shared,id));
    assert(!a::tone_ready(shared,sizeof shared,{id.epoch,id.transaction+1}));
    for(size_t i=0;i<64;++i){shared[256+i]^=1;assert(!a::tone_ready(shared,sizeof shared,id));shared[256+i]^=1;}
    assert(client.collect(true,r,status)&&status==Status::Complete);
    assert(a::publish(shared,sizeof shared,id,900,true)&&a::collect(shared,sizeof shared,id,900));
    assert(!d::collect(shared,sizeof shared,id,got_diag)&&!a::tone_ready(shared,sizeof shared,id));
    assert(client.submit(request)&&producer.accept(got));
    id=client.identity();assert(!d::collect(shared,sizeof shared,id,got_diag));
    assert(producer.complete(Status::NoData,nullptr,true));
    raw.rails=17;assert(d::publish(shared,sizeof shared,id,raw));
    assert(d::collect(shared,sizeof shared,id,got_diag)&&got_diag.rails==17);
    assert(!a::tone_ready(shared,sizeof shared,id)&&!a::publish(shared,sizeof shared,id,900,true));
    assert(client.collect(true,r,status)&&status==Status::NoData);
    namespace g=neptun_indicator::gain_reset;
    unsigned index=99;
    assert(!g::send(shared,sizeof shared,id,8,g::request));
    assert(g::send(shared,sizeof shared,id,3,g::request)&&g::pending(shared));
    assert(g::receive(shared,sizeof shared,id,g::request,index)&&index==3);
    assert(!g::receive(shared,sizeof shared,id,g::ack,index));
    assert(!g::receive(shared,sizeof shared,{id.epoch+1,id.transaction},g::request,index));
    for(size_t i=0;i<64;++i){shared[256+i]^=1;assert(!g::receive(shared,sizeof shared,id,g::request,index));shared[256+i]^=1;}
    assert(!a::tone_ready(shared,sizeof shared,id));
    assert(g::send(shared,sizeof shared,id,3,g::ack)&&!g::pending(shared));
    assert(g::receive(shared,sizeof shared,id,g::ack,index)&&index==3);
    assert(client.submit(request)&&producer.accept(got));
    id=client.identity();assert(!g::send(shared,sizeof shared,id,1,g::request));
    assert(!g::receive(shared,sizeof shared,id,g::ack,index));
    assert(producer.complete(Status::DmaError,nullptr,true)&&client.collect(true,r,status));
    assert(g::send(shared,sizeof shared,id,1,g::request)&&g::receive(shared,sizeof shared,id,g::request,index)&&index==1);
    std::puts("A08_GAIN_RESET_HOST_PASS");
    std::puts("A08_DIAGNOSTIC_PIGGYBACK_HOST_PASS");
    std::puts("A08_AUDIO_ACK_HOST_PASS");
}
