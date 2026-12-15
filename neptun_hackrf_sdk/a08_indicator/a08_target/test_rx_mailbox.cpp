// SPDX-License-Identifier: GPL-2.0-or-later
#include "rx_mailbox.hpp"
#include "audio_ack.hpp"
#include "pcm_control.hpp"
#include "ipc_transaction.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
using namespace neptun_indicator;
using namespace neptun_ipc;
int main(){
    uint8_t b[512]{},prefix[256];
    for(unsigned i=0;i<256;++i)b[i]=prefix[i]=uint8_t(i^0x5a);
    SharedWindow wire(b,sizeof b);IndicatorClient client(wire);IndicatorProducer producer(wire);
    const uint64_t epoch=0x1234567800000001ULL;
    assert(client.open(epoch)&&producer.open(epoch));
    const IndicatorRequest req{1,2,99900000,100100000};
    unsigned corrupt=0;
    for(unsigned n=0;n<=200;++n){
        assert(client.submit(req));const auto id=client.identity();
        uint8_t request_before[64],request_after[64];
        assert(wire.snapshot(Kind::Request,id,request_before,sizeof request_before));
        assert(!rx_mailbox::done_hint(b)&&!rx_mailbox::publish(b,id,201));
        assert(rx_mailbox::publish(b,id,uint16_t(n))&&!rx_mailbox::publish(b,id,0));
        assert(wire.snapshot(Kind::Request,id,request_after,sizeof request_after)&&
               !std::memcmp(request_before,request_after,sizeof request_before));
        uint16_t delay=0;
        assert(rx_mailbox::read(b,id,rx_mailbox::request,delay)&&delay==n);
        assert(!rx_mailbox::read(b,{id.epoch+65536,id.transaction},rx_mailbox::request,delay));
        for(unsigned i=0;i<rx_mailbox::bytes;++i){
            b[rx_mailbox::offset+i]^=1;
            assert(!rx_mailbox::read(b,id,rx_mailbox::request,delay));
            b[rx_mailbox::offset+i]^=1;++corrupt;
        }
        IndicatorRequest got{};assert(producer.accept(got));
        assert(got.profile==req.profile&&got.channel==req.channel&&got.start_hz==req.start_hz&&got.stop_hz==req.stop_hz);
        IndicatorResult r{};r.profile=1;r.channel=2;r.sequence=n+1;r.ticks_per_second=1000;
        r.valid_mask=1;r.quality=1;r.unit=1;
        const unsigned variant=n%4;
        const auto expected=variant<2?Status::Complete:variant==2?Status::NoData:Status::DmaError;
        assert(producer.complete(expected,expected==Status::Complete?&r:nullptr,true));
        assert(!rx_mailbox::done_hint(b)&&!rx_mailbox::read(b,id,rx_mailbox::request,delay));
        assert(!rx_mailbox::publish(b,id,0));
        rf_diag::Stats raw{},measured{};raw.rate=10000000;raw.peak_power=100;raw.sum_power=20480;
        raw.rails=variant==2?17:0;
        if(variant==0)assert(rf_diag::publish(b,sizeof b,id,raw));
        else if(variant==2)assert(audio_ack::publish(b,sizeof b,id,17,true,true));
        else assert(rf_diag::publish_empty(b,sizeof b,id));
        assert(rx_mailbox::done_hint(b));
        uint16_t rails=0;
        assert(audio_ack::collect_retired(b,sizeof b,id,10000000,measured,rails)&&rails==(variant==2?17:0));
        assert(!audio_ack::collect_retired(b,sizeof b,{id.epoch,id.transaction+1},10000000,measured,rails));
        for(unsigned i=0;i<64;++i){
            b[window_offset+request_offset+i]^=1;
            assert(!audio_ack::collect_retired(b,sizeof b,id,10000000,measured,rails));
            b[window_offset+request_offset+i]^=1;++corrupt;
        }
        Status status=Status::Fault;IndicatorResult actual{};
        assert(client.collect(true,actual,status)&&status==expected);
        if(variant<2){
            assert(audio_ack::tone_ready(b,sizeof b,id));
            assert(audio_ack::publish(b,sizeof b,id,900,true)&&audio_ack::collect(b,sizeof b,id,900));
        }else assert(!audio_ack::tone_ready(b,sizeof b,id));
        assert(!std::memcmp(b,prefix,sizeof prefix));
    }
#if !defined(NEPTUN_RF_CAL_ROLE)
    // New dialect: keep all 201 legacy transactions above unchanged.
    unsigned pcm_checks=0;
    for(uint8_t mode:{uint8_t(1),uint8_t(2)})for(unsigned frames=0;frames<=pcm_control::max_frames;++frames){
        assert(client.submit(req));const auto id=client.identity();
        assert(!rx_mailbox::publish(b,id,0,3));
        assert(rx_mailbox::publish(b,id,20,mode));
        uint8_t read_mode=0;uint16_t delay=0;
        assert(rx_mailbox::read(b,id,rx_mailbox::request,delay,read_mode)&&delay==20&&read_mode==mode);
        for(unsigned k=0;k<32;++k){
            b[rx_mailbox::offset+k]^=1;
            assert(!rx_mailbox::read(b,id,rx_mailbox::request,delay,read_mode));
            b[rx_mailbox::offset+k]^=1;
        }
        IndicatorRequest got{};assert(producer.accept(got));
        IndicatorResult r{};r.profile=1;r.channel=2;r.sequence=202+pcm_checks;r.ticks_per_second=1000;
        r.valid_mask=1;r.quality=1;r.unit=1;
        assert(producer.complete(Status::Complete,&r,true));
        rf_diag::Stats raw{};raw.rate=5000000;raw.sum_power=2048;raw.peak_power=1;
        assert(rf_diag::publish(b,sizeof b,id,raw));
        Status status=Status::Fault;IndicatorResult actual{};
        assert(client.collect(true,actual,status)&&status==Status::Complete);
        assert(!pcm_control::send(b,sizeof b,id,pcm_control::request,mode,1));
        assert(pcm_control::send(b,sizeof b,id,pcm_control::request,mode));
        unsigned n=99;assert(pcm_control::receive(b,sizeof b,id,pcm_control::request,read_mode,n)&&read_mode==mode&&!n);
        for(unsigned k=0;k<64;++k){
            b[window_offset+request_offset+k]^=1;
            assert(!pcm_control::receive(b,sizeof b,id,pcm_control::request,read_mode,n));
            b[window_offset+request_offset+k]^=1;
        }
        assert(!pcm_control::send(b,sizeof b,id,pcm_control::ack,uint8_t(3-mode),frames));
        assert(pcm_control::send(b,sizeof b,id,pcm_control::ack,mode,frames));
        assert(pcm_control::receive(b,sizeof b,id,pcm_control::ack,read_mode,n)&&read_mode==mode&&n==frames);
        assert(!pcm_control::send(b,sizeof b,id,pcm_control::ack,mode,frames));
        assert(!std::memcmp(b,prefix,sizeof prefix));++pcm_checks;
    }
    std::printf("A09_PCM_CONTROL_HOST_PASS cases=%u\n",pcm_checks);
#endif
    assert(client.close(true)&&producer.close(true)&&wire.clear_after_release(true));
    assert(!std::memcmp(b,prefix,sizeof prefix));
    for(unsigned i=256;i<512;++i)assert(!b[i]);
    std::printf("A08_ASYNC_CORE_COEXIST_HOST_PASS cycles=201 corrupt=%u lower_half_unchanged\n",corrupt);
}
