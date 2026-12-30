// SPDX-License-Identifier: GPL-2.0-or-later
#include "audio_ack.hpp"
#include "rf_diag.hpp"
#include "gain_reset.hpp"
#if !defined(NEPTUN_RF_CAL_ROLE)
#include "pcm_control.hpp"
#endif
#include <cstring>
#include <initializer_list>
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
    uint16_t legacy_rails=0;
    assert(!a::collect_retired(shared,sizeof shared,id,raw.rate,retired_diag,legacy_rails,1));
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
    // F1 coverage: legacy D records carry no proof; F records are
    // checksum- and identity-bound. Complete cannot claim partial coverage.
    for(unsigned expected:{1u,2u,4u,8u}){
        for(unsigned acquired=1;acquired<=expected;++acquired){
            const uint32_t c=d::coverage(expected,acquired);
            assert(d::coverage_valid(c)&&d::full_coverage(c)==(expected==acquired));
        }
    }
    for(uint32_t c:{0u,1u,0x103u,0x201u,0x10001u,0xffffffffu})assert(!d::coverage_valid(c));
    raw.rails=0;raw.coverage=d::coverage(4,4);raw.noise_candidate=d::candidate(-1100);raw.noise_bw_hz=205247;
    assert(client.submit(request)&&producer.accept(got));id=client.identity();
    r.sequence=5;assert(producer.complete(Status::Complete,&r,true));
    auto partial=raw;partial.noise_candidate=partial.noise_bw_hz=0;partial.coverage=d::coverage(4,3);
    assert(d::valid(partial)&&d::publish_once(shared,sizeof shared,id,partial)==d::PublishResult::Failed);
    auto overloaded=partial;overloaded.coverage=raw.coverage;overloaded.rails=1;
    assert(d::valid(overloaded)&&d::publish_once(shared,sizeof shared,id,overloaded)==d::PublishResult::Failed);
    assert(d::publish(shared,sizeof shared,id,raw));
    assert(d::collect(shared,sizeof shared,id,got_diag)&&got_diag.coverage==raw.coverage&&got_diag.noise_candidate==raw.noise_candidate);
    assert(a::tone_ready(shared,sizeof shared,id));
    uint8_t f1packet[64];assert(d::read_slot(shared,sizeof shared,0xaa,f1packet));
    assert(f1packet[2]=='F');
    uint8_t oracle[64]{};
    oracle[0]=0xaa;oracle[1]='N';oracle[2]='F';oracle[3]=1;
    put32(oracle+4,raw.coverage);put32(oracle+8,id.transaction);put64(oracle+12,id.epoch);
    const uint32_t words[]={uint32_t(raw.sum_i),uint32_t(raw.sum_q),raw.sum_power,
        raw.peak_power,raw.rails,raw.rate,raw.capture_ms,raw.dsp_ms,raw.noise_candidate,raw.noise_bw_hz};
    for(unsigned i=0;i<10;++i)put32(oracle+20+i*4,words[i]);
    put32(oracle+60,checksum(oracle+1,59));
    assert(!std::memcmp(f1packet,oracle,64));
    uint16_t native_rails=0;
    assert(!a::collect_retired(shared,sizeof shared,id,raw.rate,got_diag,native_rails,2));
    assert(!a::collect_retired(shared,sizeof shared,id,5000000,got_diag,native_rails,4));
    assert(a::collect_retired(shared,sizeof shared,id,raw.rate,got_diag,native_rails,4));
    assert(got_diag.coverage==raw.coverage&&!native_rails);
    f1packet[2]='D';neptun_indicator::private_codec::put32(f1packet+60,neptun_indicator::private_codec::checksum(f1packet+1,59));
    assert(!d::decode_stats(f1packet,id,got_diag));
    // Recompute checksum, so signed payload limits are tested independently
    // of transport corruption. Preserve F1 coverage and all other words.
    unsigned signed_checks=0;
    for(unsigned offset:{20u,24u})for(int32_t value:{INT32_MIN,-262145,-262144,-1,0,1,260096,260097,INT32_MAX}){
        uint8_t test[64];std::memcpy(test,oracle,sizeof test);
        put32(test+offset,uint32_t(value));put32(test+60,checksum(test+1,59));
        const bool ok=d::decode_stats(test,id,got_diag);
        assert(ok==(value>=-262144&&value<=260096));
        if(ok)assert((offset==20?got_diag.sum_i:got_diag.sum_q)==value&&got_diag.coverage==raw.coverage);
        ++signed_checks;
    }
    std::printf("A09_SIGNED_DIAGNOSTIC_COPY_HOST_PASS cases=%u\n",signed_checks);
    assert(client.collect(true,r,status)&&status==Status::Complete);
    assert(client.submit(request)&&producer.accept(got));id=client.identity();
    assert(producer.complete(Status::NoData,nullptr,true));
    assert(d::publish(shared,sizeof shared,id,raw));
    assert(d::collect(shared,sizeof shared,id,got_diag)&&!got_diag.noise_candidate&&!got_diag.noise_bw_hz&&got_diag.coverage==raw.coverage);
    assert(!a::tone_ready(shared,sizeof shared,id));
    assert(client.collect(true,r,status)&&status==Status::NoData);
    for(uint32_t v=0;v<65536u;++v){
        const unsigned e=v&255u,n=v>>8;
        const bool old=(e==1||e==2||e==4||e==8)&&n&&n<=e;
        assert(d::coverage_valid(v)==old);
        assert(d::full_coverage(v)==(old&&n==e));
        assert(d::candidate_valid(v|0x10000u)==(v<=100||v>=63536u));
        assert(!d::coverage_valid(v|0x10000u));
    }
    // D22: compare the actual validator to the D21 expression, including
    // partial, legacy and out-of-range records independently of the encoder.
    unsigned checks=0;
    auto compare=[&](const d::Stats& s){
        const bool before=uint32_t(s.sum_i)+262144u<=522240u&&uint32_t(s.sum_q)+262144u<=522240u&&
            s.peak_power<=32768&&s.sum_power<=2048u*s.peak_power&&s.rails<=2048&&
            d::candidate_valid(s.noise_candidate)&&(!s.rails||!s.noise_candidate)&&
            (!s.coverage||(d::coverage_valid(s.coverage)&&(!s.noise_candidate||d::full_coverage(s.coverage))))&&
            ((!s.noise_candidate&&!s.noise_bw_hz)||(s.noise_candidate&&s.noise_bw_hz&&s.noise_bw_hz<=2u*s.rate))&&
            (s.rate==5000000||s.rate==10000000||s.rate==20000000);
        assert(d::valid(s)==before);
        ++checks;
    };
    d::Stats probe{};
    probe.rate=20000000;
    for(uint32_t c=0;c<65536u;++c)for(unsigned active:{0u,1u}){
        probe.noise_candidate=active?d::candidate(-1100):0u;
        probe.noise_bw_hz=active;
        probe.coverage=c;compare(probe);
        probe.coverage=c|0x10000u;compare(probe);
    }
    for(uint32_t rate:{0u,4999999u,5000000u,10000000u,20000000u,20000001u,0xffffffffu})
    for(uint32_t c:{0u,0x101u,0x104u,0x404u,0x808u,0x809u,0xffffffffu})
    for(uint32_t candidate:{0u,1u,65536u,65636u,65637u,129071u,129072u,131071u,131072u})
    for(uint32_t rails:{0u,1u,2048u,2049u,0xffffffffu})
    for(uint32_t bw:{0u,1u,rate*2u,rate*2u+1u,0xffffffffu}){
        probe.rate=rate;probe.coverage=c;probe.rails=rails;
        probe.noise_candidate=candidate;probe.noise_bw_hz=bw;compare(probe);
    }
    std::printf("D22_DIAG_MATCH=%u\n",checks);
    // Replay varied canonical diagnostic records through the actual
    // publisher and decoder; independent LE oracle checks every byte.
    uint32_t payload_rng=0x601599u;
    for(unsigned i=0;i<4096;++i){
        payload_rng=1664525u*payload_rng+1013904223u;
        raw.sum_i=int32_t(payload_rng%522241u)-262144;
        raw.sum_q=-raw.sum_i;
        if(raw.sum_q>260096)raw.sum_q=260096;
        raw.peak_power=payload_rng%32769u;
        raw.sum_power=payload_rng%(2048u*raw.peak_power+1u);
        raw.capture_ms=payload_rng;raw.dsp_ms=~payload_rng;
        raw.noise_candidate=d::candidate(int16_t(int(payload_rng%2101u)-2000));
        raw.noise_bw_hz=1u+payload_rng%(2u*raw.rate);
        assert(client.submit(request)&&producer.accept(got));id=client.identity();
        r.sequence=6+i;assert(producer.complete(Status::Complete,&r,true));
        assert(d::publish(shared,sizeof shared,id,raw));
        put32(oracle+8,id.transaction);put64(oracle+12,id.epoch);
        const uint32_t varied[]={uint32_t(raw.sum_i),uint32_t(raw.sum_q),raw.sum_power,
            raw.peak_power,raw.rails,raw.rate,raw.capture_ms,raw.dsp_ms,raw.noise_candidate,raw.noise_bw_hz};
        for(unsigned k=0;k<10;++k)put32(oracle+20+k*4,varied[k]);
        put32(oracle+60,checksum(oracle+1,59));
        assert(d::read_slot(shared,sizeof shared,0xaa,f1packet)&&!std::memcmp(oracle,f1packet,64));
        assert(d::collect(shared,sizeof shared,id,got_diag)&&
            got_diag.sum_i==raw.sum_i&&got_diag.sum_q==raw.sum_q&&
            got_diag.sum_power==raw.sum_power&&got_diag.peak_power==raw.peak_power&&
            got_diag.rails==raw.rails&&got_diag.rate==raw.rate&&
            got_diag.capture_ms==raw.capture_ms&&got_diag.dsp_ms==raw.dsp_ms&&
            got_diag.noise_candidate==raw.noise_candidate&&got_diag.noise_bw_hz==raw.noise_bw_hz&&
            got_diag.coverage==raw.coverage);
        assert(client.collect(true,r,status)&&status==Status::Complete);
    }
    // Downstream gain-reset regression expects a NoData retirement
    // without a committed raw diagnostic. Restore that exact state.
    assert(client.submit(request)&&producer.accept(got));id=client.identity();
    assert(producer.complete(Status::NoData,nullptr,true)&&client.collect(true,r,status));
    std::puts("A09_F1_PAYLOAD_COPY_HOST_PASS records=4096");
    std::puts("A09_F1_COMPACT_CODEC_EXACT_HOST_PASS cases=65536");
    std::puts("A09_F1_COVERAGE_HOST_PASS");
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
#if !defined(NEPTUN_RF_CAL_ROLE)
    // Real wire/identity/CRC checks against independent payload predicates.
    namespace pcm=neptun_indicator::pcm_control;
    uint8_t audio_mode=99;unsigned frames=999;
    d::write_control(shared,id,pcm::ack,'P',1,240);
    assert(!pcm::receive(shared,sizeof shared,id,pcm::ack,audio_mode,frames)&&audio_mode==99&&frames==999);
    assert(client.submit(request)&&producer.accept(got));id=client.identity();
    ++r.sequence;assert(producer.complete(Status::Complete,&r,true)&&client.collect(true,r,status));
    unsigned command_checks=0;
    for(uint8_t marker:{g::request,g::ack,pcm::request,pcm::ack}){
        const bool is_pcm=marker==pcm::request||marker==pcm::ack;
        for(unsigned v=0;v<256;++v)for(unsigned aux=0;aux<256;++aux){
            d::write_control(shared,id,marker,is_pcm?'P':'G',uint8_t(v),uint8_t(aux));
            const bool expected=is_pcm?(v>=1&&v<=2&&aux<=240&&(marker==pcm::ack||!aux)):(v<8&&!aux);
            index=99;audio_mode=99;frames=999;
            if(is_pcm){
                assert(pcm::receive(shared,sizeof shared,id,marker,audio_mode,frames)==expected);
                assert(audio_mode==(expected?v:99)&&frames==(expected?aux:999));
                assert(!g::receive(shared,sizeof shared,id,marker,index)&&index==99);
            }else{
                assert(g::receive(shared,sizeof shared,id,marker,index)==expected);
                assert(index==(expected?v:99));
                assert(!pcm::receive(shared,sizeof shared,id,marker,audio_mode,frames)&&audio_mode==99&&frames==999);
            }
            ++command_checks;
        }
    }
    d::write_control(shared,id,pcm::ack,'P',2,240);
    for(unsigned i=0;i<64;++i){
        shared[256+i]^=1;audio_mode=99;frames=999;
        assert(!pcm::receive(shared,sizeof shared,id,pcm::ack,audio_mode,frames)&&audio_mode==99&&frames==999);
        shared[256+i]^=1;
    }
    assert(!pcm::receive(shared,sizeof shared,{id.epoch+1,id.transaction},pcm::ack,audio_mode,frames));
    assert(pcm::receive(shared,sizeof shared,id,pcm::ack,audio_mode,frames)&&audio_mode==2&&frames==240);
    std::printf("A09_R3_SHARED_COMMAND_HOST_PASS cases=%u\n",command_checks);
#endif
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
