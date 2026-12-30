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
    for(unsigned code=0;code<256;code++){
        uint8_t mem[512]{};
        SharedWindow win(mem,sizeof mem);IndicatorClient c(win);
        assert(c.open(epoch)&&c.submit(req));
        const unsigned k=code&7;
        bool accept=code<24&&(k==1||k==3||k==4||k==5);
        assert(rx_mailbox::publish_mode(mem,c.identity(),200,uint8_t(code),0)==accept);
        if(!accept)continue;
        uint8_t kind=0;uint32_t source=0;uint16_t wait=0;
        auto read=[&](){return rx_mailbox::read_mode(mem,c.identity(),rx_mailbox::request,wait,kind,source);};
        assert(read()&&wait==200&&kind==code&&!source);
        for(unsigned i=0;i<256;i++){
            auto& v=mem[rx_mailbox::offset+i/8];v^=uint8_t(1u<<(i%8));
            assert(!read());v^=uint8_t(1u<<(i%8));
        }
    }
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
#if !defined(NEPTUN_RF_CAL_ROLE)
            for(bool drained:{false,true})for(bool armed:{false,true}){
                if(drained&&!armed)continue;
                uint8_t trial[512],old[512];
                std::memcpy(trial,b,sizeof b);std::memcpy(old,b,sizeof b);
                assert(audio_ack::publish(old,sizeof old,id,900,drained));
                const bool ok=audio_ack::play_and_publish(trial,sizeof trial,id,900,[&](auto prepare){
                    if(armed)prepare();
                    assert(!std::memcmp(trial,b,sizeof b));
                    return drained;
                });
                assert(ok==drained&&!std::memcmp(trial,old,sizeof old));
            }
            // Invalidate the retired record during output. No success or error
            // receipt may overwrite a changed transaction.
            uint8_t invalid[512];std::memcpy(invalid,b,sizeof b);
            assert(!audio_ack::play_and_publish(invalid,sizeof invalid,id,900,[&](auto prepare){
                prepare();
                invalid[window_offset+request_offset]^=1;
                return true;
            }));
            invalid[window_offset+request_offset]^=1;
            assert(!std::memcmp(invalid,b,sizeof b));
#endif
            assert(audio_ack::publish(b,sizeof b,id,900,true)&&audio_ack::collect(b,sizeof b,id,900));
        }else assert(!audio_ack::tone_ready(b,sizeof b,id));
        assert(!std::memcmp(b,prefix,sizeof prefix));
    }
#if !defined(NEPTUN_RF_CAL_ROLE)
    // Compare common encoding against an independently written legacy byte layout.
    for(uint8_t type:{uint8_t('G'),uint8_t('P'),uint8_t('R'),uint8_t('T')})
        for(unsigned value=0;value<256;++value){
            uint8_t a[64]{},z[64]{};
            const Identity id{epoch+value,0x10203040u+value};
            const uint8_t marker=uint8_t(0xa8+(value&7u)),aux=uint8_t(value^0x55);
            const uint32_t word=0x12345678u+value;
            private_codec::encode_retired(a,id,marker,type,uint8_t(value),aux,word);
            z[0]=marker;z[1]='N';z[2]=type;z[3]=1;z[4]=uint8_t(value);z[5]=aux;
            for(unsigned j=0;j<4;++j){z[8+j]=uint8_t(id.transaction>>(8*j));z[20+j]=uint8_t(word>>(8*j));}
            for(unsigned j=0;j<8;++j)z[12+j]=uint8_t(id.epoch>>(8*j));
            const uint32_t crc=neptun_ipc::checksum(z+1,59);
            for(unsigned j=0;j<4;++j)z[60+j]=uint8_t(crc>>(8*j));
            assert(!std::memcmp(a,z,sizeof a));
        }
    // New dialect: keep all 201 legacy transactions above unchanged.
    unsigned pcm_checks=0;
    for(uint8_t mode:{uint8_t(1),uint8_t(2)})for(unsigned frames=0;frames<=pcm_control::max_frames;++frames){
        assert(client.submit(req));const auto id=client.identity();
        assert(!rx_mailbox::publish(b,id,0,3));
        // Operator removed ACT/MIX. Reject the former request both through
        // the publisher and as a valid-checksum legacy byte record.
        assert(!rx_mailbox::publish(b,id,20,mode));
        assert(rx_mailbox::publish(b,id,20,0));
        uint8_t read_mode=0;uint16_t delay=0;
        uint8_t legacy[32];
        std::memcpy(legacy,b+rx_mailbox::offset,sizeof legacy);
        legacy[3]=2;private_codec::put32(legacy+20,mode);
        private_codec::put32(legacy+28,private_codec::checksum(legacy+1,27));
        uint8_t saved[32];std::memcpy(saved,b+rx_mailbox::offset,sizeof saved);
        private_codec::publish(b+rx_mailbox::offset,legacy,sizeof legacy);
        assert(!rx_mailbox::read(b,id,rx_mailbox::request,delay,read_mode));
        private_codec::publish(b+rx_mailbox::offset,saved,sizeof saved);
        assert(rx_mailbox::read(b,id,rx_mailbox::request,delay,read_mode)&&delay==20&&!read_mode);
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
    unsigned shared_checks=0;
    for(unsigned k=0;k<32;++k){
        assert(client.submit(req));const auto id=client.identity();
        const uint32_t origin=k&1u?id.transaction-1:0;
        const uint16_t delay0=origin?0:20;
        assert(!rx_mailbox::publish(b,id,0,0,id.transaction,true));
        assert(!rx_mailbox::publish(b,id,0,0,id.transaction-1,false));
        assert(!rx_mailbox::publish(b,id,1,0,id.transaction-1,true));
        assert(!rx_mailbox::publish(b,id,0,1,0,true));
        assert(rx_mailbox::publish(b,id,delay0,0,origin,true));
        uint8_t mode=99;uint16_t delay=99;uint32_t source=99;bool muted=false;
        assert(!rx_mailbox::read(b,id,rx_mailbox::request,delay,mode));
        assert(rx_mailbox::read(b,id,rx_mailbox::request,delay,mode,source,muted)&&
               delay==delay0&&!mode&&source==origin&&muted);
        for(unsigned bit=0;bit<256;++bit){
            b[rx_mailbox::offset+bit/8]^=uint8_t(1u<<(bit%8));
            assert(!rx_mailbox::read(b,id,rx_mailbox::request,delay,mode,source,muted));
            b[rx_mailbox::offset+bit/8]^=uint8_t(1u<<(bit%8));++shared_checks;
        }
        IndicatorRequest got{};assert(producer.accept(got));
        IndicatorResult r{};r.profile=1;r.channel=2;r.sequence=202+pcm_checks+k;
        r.ticks_per_second=1000;r.valid_mask=1;r.quality=1;r.unit=1;
        assert(producer.complete(Status::Complete,&r,true));
        rf_diag::Stats raw{};raw.rate=5000000;raw.sum_power=2048;raw.peak_power=1;
        assert(rf_diag::publish(b,sizeof b,id,raw));
        Status status=Status::Fault;IndicatorResult actual{};
        assert(client.collect(true,actual,status)&&status==Status::Complete);
        assert(!std::memcmp(b,prefix,sizeof prefix));
    }
    std::printf("A09_MUT_REUSE_MAILBOX_HOST_PASS transactions=32 corrupt=%u\n",shared_checks);
    for(uint16_t delay0:{uint16_t(0),uint16_t(20),uint16_t(200)}){
        assert(client.submit(req));const auto id=client.identity();
        assert(!rx_mailbox::publish(b,id,delay0,0,0,false,true));
        assert(!rx_mailbox::publish(b,id,delay0,1,0,true,true));
        assert(!rx_mailbox::publish(b,id,delay0,0,id.transaction-1,true,true));
        assert(rx_mailbox::publish(b,id,delay0,0,0,true,true));
        uint8_t mode=99;uint16_t delay=99;uint32_t source=99;bool muted=false,solo=false;
        assert(!rx_mailbox::read(b,id,rx_mailbox::request,delay,mode,source,muted));
        auto accept=[&](){return rx_mailbox::read(b,id,rx_mailbox::request,delay,mode,source,muted,&solo);};
        assert(accept()&&solo&&muted&&!mode&&!source&&delay==delay0);
        for(unsigned bit=0;bit<256;++bit){
            b[rx_mailbox::offset+bit/8]^=uint8_t(1u<<(bit%8));
            assert(!accept());
            b[rx_mailbox::offset+bit/8]^=uint8_t(1u<<(bit%8));
        }
        IndicatorRequest got{};assert(producer.accept(got));
        IndicatorResult r{};r.profile=1;r.channel=2;r.sequence=id.transaction;r.ticks_per_second=1000;
        r.valid_mask=1;r.quality=1;r.unit=1;
        assert(producer.complete(Status::Complete,&r,true));
        rf_diag::Stats raw{},check{};raw.rate=5000000;raw.sum_power=2048;raw.peak_power=1;
        raw.coverage=rf_diag::coverage(2,2);
        assert(rf_diag::publish(b,sizeof b,id,raw));
        uint16_t rails=0;
        assert(!audio_ack::collect_retired(b,sizeof b,id,5000000,check,rails,1));
        assert(audio_ack::collect_retired(b,sizeof b,id,5000000,check,rails,2));
        Status status=Status::Fault;IndicatorResult actual{};
        assert(client.collect(true,actual,status)&&status==Status::Complete);
        assert(!std::memcmp(b,prefix,sizeof prefix));
    }
    std::puts("SOLO_RX_MAILBOX_PASS: 3 accepted pairs, 768 rejected corruptions");

#endif
    assert(client.close(true)&&producer.close(true)&&wire.clear_after_release(true));
    assert(!std::memcmp(b,prefix,sizeof prefix));
    for(unsigned i=256;i<512;++i)assert(!b[i]);
    std::printf("A08_ASYNC_CORE_COEXIST_HOST_PASS cycles=201 corrupt=%u lower_half_unchanged\n",corrupt);
}
