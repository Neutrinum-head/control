// SPDX-License-Identifier: GPL-2.0-or-later
#include "controller_audio.hpp"
#include "bench_transaction.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_indicator;
namespace ca=controller_audio;
namespace au=audio_service;
namespace sg=session_gate;
namespace bt=bench_transaction;
struct Mock{
    bool accept=true;unsigned tones{},silences{};
    bool begin(){return true;}
    bool tone(uint32_t hz,uint32_t rate){assert(au::valid_tone(hz,rate));++tones;return accept;}
    bool silence(){++silences;return accept;}
    bool stop(){return true;}
    bool release(){return true;}
};
struct Owner{
    Mock backend;au::Service<Mock> service{backend};
    au::Lease lease{true,true,true,true};
    static bool apply(void* p,uint16_t hz){
        auto& o=*static_cast<Owner*>(p);
        return ca::apply_tone(o.service,o.lease,hz);
    }
};
int main(){
    uint8_t shared[512]{};
    neptun_ipc::SharedWindow window(shared,sizeof shared);
    neptun_ipc::IndicatorProducer producer(window);
    Owner owner;
    assert(owner.service.begin(owner.lease,48000)==au::Result::Ok);
    ca::Controller controller(window,{&owner,Owner::apply});
    assert(controller.begin(true)&&producer.open(controller.epoch()));
    constexpr uint8_t all=sg::Image|sg::Transport|sg::Audio;
    const auto e=controller.epoch();
    assert(controller.observe({e,all,all,0,0}));
    assert(controller.sound(true));
    channel::Settings cfg{};
    cfg.profile_generation=7;cfg.id=9;cfg.range={99900000,100100000};cfg.max_age_us=1000000;cfg.audio=true;
    channel::State state;assert(state.configure(cfg,0,7000000000LL)&&state.set_running(true));
    const neptun_ipc::IndicatorRequest req{7,9,99900000,100100000};
    IQ8 samples[4]={{32,0},{64,0},{32,0},{64,0}};
    auto acquire=[&](bounded::Block& b){return bounded::collect<bounded::Path::FloatCorrected>(samples,4,b)?bt::Capture::Complete:bt::Capture::Fault;};
    uint64_t seq=0,t=1000;
    auto clock=[&](){return bt::Stamp{true,t/1000,t,1000};};
    auto transaction=[&](){assert(controller.submit(req));assert(bt::serve(producer,state,seq,{true,false,20000000},acquire,clock));};
    assert(!controller.pending_sound(true)&&!controller.pending());
    transaction();
    assert(controller.pending()&&!controller.submit(req));
    const auto tones=owner.backend.tones,silences=owner.backend.silences;
    assert(controller.pending_sound(false)&&controller.pending_sound(true));
    assert(owner.backend.tones==tones&&owner.backend.silences==silences);
    assert(controller.collect(true,{true,t},t,1000000));
    assert(!controller.pending());
    assert(controller.view().end_us==t&&controller.view().row.flags&presentation::Fresh);
    static_assert(sizeof(controller.view())==32,"compact controller result");
    assert(controller.view().quality()==channel::Quality::Fresh&&controller.acknowledged_tone()>0&&owner.backend.tones==1);
    assert(controller.sound(false)&&controller.acknowledged_tone()==0&&owner.backend.silences==1);
    assert(controller.sound(true)&&controller.acknowledged_tone()>0);
    assert(controller.expire(t+1000001,1000000)&&controller.acknowledged_tone()==0);
    assert(controller.view().quality()!=channel::Quality::Fresh);
    t+=2000000;transaction();
    assert(!controller.collect(true,{true,t},t+1000001,1000000));
    assert(!controller.pending()&&!controller.acknowledged_tone());
    t+=2000000;transaction();
    assert(controller.collect(true,{true,t},t,1000000)&&controller.acknowledged_tone()>0);
    // Threshold uses the exact accepted LED count, not another RF model.
    for(unsigned threshold=1;threshold<=60;++threshold){
        t+=1000;transaction();
        ca::GuardState guard{uint8_t(threshold),false};
        assert(controller.collect(true,{true,t},t,1000000,&guard));
        const auto& row=controller.view().row;
        const auto expected=((row.flags&presentation::PrimaryBar)&&row.primary_count>=threshold)||((row.flags&presentation::SecondaryBar)&&row.secondary_count>=threshold)?ca::alarm_hz:0;
        assert(controller.acknowledged_tone()==expected);
        assert(guard.active==(expected!=0));
    }
    // Independent exhaustive truth table: each bar alone, both, neither, invalid and edge thresholds.
    unsigned cases=0;
    for(unsigned flags=0;flags<4;++flags)for(unsigned a=0;a<=60;++a)for(unsigned b=0;b<=60;++b){
        presentation::Row row{};
        row.flags=uint8_t((flags&1?presentation::PrimaryBar:0)|(flags&2?presentation::SecondaryBar:0));
        row.primary_count=uint8_t(a);row.secondary_count=uint8_t(b);
        for(unsigned threshold=0;threshold<=61;++threshold){
            const bool expected=threshold>=1&&threshold<=60&&((flags&1&&a>=threshold)||(flags&2&&b>=threshold));
            assert(ca::alarm_crossed(row,uint8_t(threshold))==expected);++cases;
        }
    }
    for(unsigned t=0;t<=255;++t)for(bool previous:{false,true})
        assert(ca::alarm_threshold(uint8_t(t),previous)==t-(previous&&t>1&&t<=60));
    for(unsigned t=0;t<=255;++t)for(bool ack:{false,true})for(bool changed:{false,true})
        assert(ca::alarm_latched(uint8_t(t),ack,changed)==(t!=0&&ack&&!changed));
    const auto& r=controller.view().row;
    unsigned level=0;
    if(r.flags&presentation::PrimaryBar)level=r.primary_count;
    if((r.flags&presentation::SecondaryBar)&&r.secondary_count>level)level=r.secondary_count;
    assert(level>=1&&level<60);
    for(bool previous:{false,true}){
        t+=1000;transaction();
        ca::GuardState guard{uint8_t(level+1),previous};
        assert(controller.collect(true,{true,t},t,1000000,&guard));
        assert(controller.acknowledged_tone()==(previous?ca::alarm_hz:0));
        assert(guard.active==previous);
    }
    ca::GuardState borrowed{1,true};
    t+=1000;transaction();
    assert(controller.pending_sound(false));
    assert(controller.collect(true,{true,t},t,1000000,&borrowed));
    assert(!borrowed.active&&!controller.acknowledged_tone());
    t+=1000;transaction();assert(controller.pending_sound(true));
    borrowed.active=true;
    assert(!controller.collect(true,{true,t},t+1000001,1000000,&borrowed));
    assert(!borrowed.active&&!controller.acknowledged_tone());
    // An unpublished transaction cannot modify the prior channel's latch.
    t+=2000000;transaction();assert(controller.pending_sound(false));
    borrowed.active=true;
    assert(controller.collect(true,{true,t},t,1000000));
    assert(borrowed.active&&!controller.acknowledged_tone());
    std::printf("GUARD_DUAL_BAR_HOST_PASS %u cases; per-channel hysteresis\n",cases);
    assert(controller.stop()&&!controller.acknowledged_tone()&&!controller.close());
    assert(owner.service.stop(owner.lease)==au::Result::Ok);
    assert(!controller.close());
    assert(owner.service.release(owner.lease,true)==au::Result::Ok);
    assert(producer.close(true));
    assert(controller.observe({e,all,0,all,all})&&controller.close());
    assert(controller.editable()&&controller.begin(false)&&producer.open(controller.epoch()));
    constexpr uint8_t core=sg::Image|sg::Transport;
    assert(controller.observe({controller.epoch(),core,core,0,0}));
    assert(!controller.sound(true));
    t+=2000000;transaction();
    assert(!controller.pending_sound(true)&&controller.pending_sound(false));
    assert(controller.collect(true,{true,t},t,1000000)&&!controller.acknowledged_tone());
    assert(controller.stop()&&producer.close(true));
    assert(controller.observe({controller.epoch(),core,0,core,core})&&controller.close());
    assert(owner.service.begin(owner.lease,48000)==au::Result::Ok);
    assert(controller.begin(true)&&producer.open(controller.epoch()));
    assert(controller.observe({controller.epoch(),all,all,0,0})&&controller.sound(true));
    owner.backend.accept=false;
    t+=2000000;transaction();
    assert(!controller.collect(true,{true,t},t,1000000)&&controller.state()==sg::State::Fault);
    assert(controller.view().quality()!=channel::Quality::Fresh);
    assert(!controller.begin(false));
    std::puts("A08_CONTROLLER_AUDIO_HOST_PASS MOCK_AUDIO");
}
