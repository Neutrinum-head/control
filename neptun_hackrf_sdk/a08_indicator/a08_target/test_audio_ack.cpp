// SPDX-License-Identifier: GPL-2.0-or-later
#include "audio_ack.hpp"
#include "rf_diag.hpp"
#include "gain_reset.hpp"
#include <cstring>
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
    neptun_indicator::rf_diag::Stats retired_diag{};
    assert(a::collect_measurement(shared,sizeof shared,id,10000000,retired_diag)==30&&!retired_diag.rate);
    assert(!a::collect_measurement(shared,sizeof shared,{id.epoch,id.transaction+1},10000000,retired_diag));
    assert(!a::overload_count(shared,sizeof shared,{9,id.transaction+1}));
    assert(!a::collect(shared,sizeof shared,id,30));
    for(size_t i=0;i<a::size;++i){shared[256+i]^=1;assert(!a::overload_count(shared,sizeof shared,id));
        assert(!a::collect_measurement(shared,sizeof shared,id,10000000,retired_diag)&&!retired_diag.rate);shared[256+i]^=1;}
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
    raw.rails=0;
    raw.noise_candidate=d::candidate(-1100);
    raw.noise_bw_hz=205247;
    auto invalid_bw=raw;invalid_bw.noise_bw_hz=0;assert(!d::valid(invalid_bw));
    invalid_bw.noise_bw_hz=2u*raw.rate+1u;assert(!d::valid(invalid_bw));
    assert(raw.noise_candidate&&d::candidate_valid(raw.noise_candidate));
    assert(!d::candidate(-2001)&&!d::candidate(101)&&!d::candidate_valid(0x20000));
    assert(d::publish_once(shared,sizeof shared,id,invalid_bw)==d::PublishResult::InvalidStats);
    assert(d::publish_once(shared,sizeof shared,{id.epoch,id.transaction+1},raw)==d::PublishResult::Failed);
    assert(d::publish_once(shared,sizeof shared,id,raw)==d::PublishResult::Published);
    assert(d::collect(shared,sizeof shared,id,got_diag)&&a::tone_ready(shared,sizeof shared,id));
    assert(!a::collect_measurement(shared,sizeof shared,id,10000000,retired_diag)&&retired_diag.rate==raw.rate);
    assert(retired_diag.sum_i==raw.sum_i&&retired_diag.sum_q==raw.sum_q&&retired_diag.sum_power==raw.sum_power&&
        retired_diag.peak_power==raw.peak_power&&retired_diag.rails==raw.rails&&retired_diag.capture_ms==raw.capture_ms&&retired_diag.dsp_ms==raw.dsp_ms);
    assert(retired_diag.noise_candidate==raw.noise_candidate&&retired_diag.noise_bw_hz==raw.noise_bw_hz);
    assert(!a::collect_measurement(shared,sizeof shared,id,5000000,retired_diag)&&!retired_diag.rate);
    assert(!a::tone_ready(shared,sizeof shared,{id.epoch,id.transaction+1}));
    for(size_t i=0;i<64;++i){shared[256+i]^=1;assert(!a::tone_ready(shared,sizeof shared,id));
        assert(!a::collect_measurement(shared,sizeof shared,id,10000000,retired_diag)&&!retired_diag.rate);shared[256+i]^=1;}
    assert(client.collect(true,r,status)&&status==Status::Complete);
    assert(a::publish(shared,sizeof shared,id,900,true)&&a::collect(shared,sizeof shared,id,900));
    assert(!d::collect(shared,sizeof shared,id,got_diag)&&!a::tone_ready(shared,sizeof shared,id));
    assert(client.submit(request)&&producer.accept(got));
    id=client.identity();assert(!d::collect(shared,sizeof shared,id,got_diag));
    assert(producer.complete(Status::NoData,nullptr,true));
    raw.rails=17;assert(!d::publish(shared,sizeof shared,id,raw));
    raw.noise_candidate=0;raw.noise_bw_hz=0;assert(d::publish(shared,sizeof shared,id,raw));
    assert(d::collect(shared,sizeof shared,id,got_diag)&&got_diag.rails==17);
    assert(a::collect_measurement(shared,sizeof shared,id,10000000,retired_diag)==17&&retired_diag.rate==10000000);
    for(size_t i=0;i<32;++i){
        shared[neptun_ipc::window_offset+neptun_ipc::completion_offset+i]^=1;
        assert(!a::collect_measurement(shared,sizeof shared,id,10000000,retired_diag)&&!retired_diag.rate);
        shared[neptun_ipc::window_offset+neptun_ipc::completion_offset+i]^=1;
    }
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
    namespace pc=neptun_indicator::private_codec;
    uint64_t rng=0x9e3779b97f4a7c15ULL;
    for(unsigned j=0;j<4096;++j){
        rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;
        const uint64_t v=j==0?0:j==1?UINT64_MAX:j==2?0x8000000000000000ULL:rng;
        for(unsigned off=0;off<8;++off){
            uint8_t a[16]{},b[16]{};
            pc::put64(a+off,v);neptun_ipc::put64(b+off,v);
            assert(!std::memcmp(a,b,sizeof a)&&pc::get64(a+off)==v);
            pc::put32(a+off,uint32_t(v));neptun_ipc::put32(b+off,uint32_t(v));
            assert(!std::memcmp(a,b,sizeof a)&&pc::get32(a+off)==uint32_t(v));
        }
    }
    uint8_t bytes[256];
    for(unsigned j=0;j<256;++j)bytes[j]=uint8_t(j^0xa5);
    for(unsigned n=0;n<=256;++n)assert(pc::checksum(bytes,n)==neptun_ipc::checksum(bytes,n));
    std::puts("A08_PRIVATE_CODEC_REFERENCE_PASS");
    std::puts("A08_GAIN_RESET_HOST_PASS");
    std::puts("A08_DIAGNOSTIC_PIGGYBACK_HOST_PASS");
    std::puts("A08_AUDIO_ACK_HOST_PASS");
}
