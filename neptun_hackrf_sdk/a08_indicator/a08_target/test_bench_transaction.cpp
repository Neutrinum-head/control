// SPDX-License-Identifier: GPL-2.0-or-later
#include "bench_transaction.hpp"
#include "ipc_display.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_indicator;
namespace bt=bench_transaction;
int main(){
    uint8_t shared[512]{};
    neptun_ipc::SharedWindow window(shared,sizeof shared);
    neptun_ipc::IndicatorClient client(window);
    neptun_ipc::IndicatorProducer producer(window);
    channel::Settings cfg{};
    cfg.profile_generation=7;cfg.id=9;cfg.range={99900000,100100000};cfg.max_age_us=1000000;
    cfg.audio=true;
    channel::State state;
    assert(state.configure(cfg,0,7000000000LL)&&state.set_running(true));
    assert(client.open(1)&&producer.open(1));
    uint64_t sequence=0;
    IQ8 samples[4]={{32,0},{64,0},{32,0},{64,0}};
    unsigned calls=0;
    auto acquire=[&](bounded::Block& b){++calls;return bounded::collect<bounded::Path::FloatCorrected>(samples,4,b)?bt::Capture::Complete:bt::Capture::Fault;};
    auto clock=[](){return bt::Stamp{true,1,1000,1000};};
    const neptun_ipc::IndicatorRequest request{7,9,99900000,100100000};
    assert(client.submit(request));
    assert(bt::serve(producer,state,sequence,{true,false,20000000},acquire,clock));
    neptun_ipc::IndicatorResult result{};
    auto status=neptun_ipc::Status::Fault;
    assert(client.collect(true,result,status)&&status==neptun_ipc::Status::Complete);
    assert(calls==1&&sequence==1&&result.sequence==1&&result.profile==7&&result.channel==9);
    const auto expected=state.snapshot(1000);
    assert(result.primary_db10==presentation::decimal_db(expected.avg.valid,expected.avg.db));
    assert(result.secondary_db10==presentation::decimal_db(expected.act.valid,expected.act.db));
    ipc_display::Received received{};
    assert(ipc_display::map(true,status,result,7,9,1,0,{true,1000},received)==ipc_display::Outcome::Ready);
    assert(received.view.record.row.primary==result.primary_db10);
    assert(client.submit(request));
    auto missing=[](bounded::Block&){return bt::Capture::NoData;};
    assert(bt::serve(producer,state,sequence,{true,false,20000000},missing,clock));
    assert(client.collect(true,result,status)&&status==neptun_ipc::Status::NoData);
    assert(sequence==1);
    assert(client.submit({7,9,99800000,100100000}));
    assert(!bt::serve(producer,state,sequence,{true,false,20000000},acquire,clock));
    assert(calls==1&&!client.collect(true,result,status)&&producer.state()==neptun_ipc::State::Fault);
    // Explicit physical slice of a logical channel, without changing CORE ABI.
    uint8_t wide_shared[512]{};
    neptun_ipc::SharedWindow wide_window(wide_shared,sizeof wide_shared);
    neptun_ipc::IndicatorClient wide_client(wide_window);
    neptun_ipc::IndicatorProducer wide_producer(wide_window);
    auto wide_cfg=cfg;wide_cfg.range={2400000000LL,2480000000LL};
    channel::State wide_state;
    assert(wide_state.configure(wide_cfg,0,7000000000LL)&&wide_state.set_running(true));
    assert(wide_client.open(2)&&wide_producer.open(2));
    uint64_t wide_sequence=0;
    const auto tile=band_plan::slice(wide_cfg.range.start,wide_cfg.range.stop,0,{});
    assert(wide_client.submit({7,9,tile.start,tile.stop}));
    assert(bt::serve(wide_producer,wide_state,wide_sequence,{true,false,20000000,nullptr,&tile},acquire,clock));
    assert(wide_client.collect(true,result,status)&&status==neptun_ipc::Status::Complete);
    const auto next=band_plan::slice(wide_cfg.range.start,wide_cfg.range.stop,tile.stop,{});
    assert(wide_client.submit({7,9,next.start,next.stop}));
    assert(bt::serve(wide_producer,wide_state,wide_sequence,{true,false,20000000,nullptr,&next},missing,clock));
    assert(wide_client.collect(true,result,status)&&status==neptun_ipc::Status::NoData);
    assert(wide_client.submit({7,9,tile.start,tile.stop}));
    assert(!bt::serve(wide_producer,wide_state,wide_sequence,{true,false,20000000,nullptr,&next},acquire,clock));
    assert(wide_producer.state()==neptun_ipc::State::Fault);
    bt::PulseMemory memory;
    bounded::Block quiet{},burst{};
    IQ8 constant[256]{},impulse[256]{};
    for(unsigned i=0;i<256;++i){constant[i]={32,0};impulse[i]={int8_t(i==128?96:0),0};}
    assert(bounded::collect<bounded::Path::FloatCorrected>(constant,256,quiet));
    assert(bounded::collect<bounded::Path::FloatCorrected>(impulse,256,burst));
    assert(memory.update(quiet,1000,cfg)<0.01);
    const auto p=memory.update(burst,2000,cfg);assert(p>95&&p<=96);
    assert(memory.update(quiet,22000,cfg)==p);
    assert(memory.update(quiet,152000,cfg)<p);
    assert(memory.update(quiet,2000000,cfg)<0.01);
    memory.reset();assert(!memory.valid);
    double max_abs=0,max_rel=0,previous=1;
    for(unsigned k=0;k<=65536;++k){
        const double x=16.0*k/65536;
        const double got=bt::pulse_decay(x),ref=std::exp(-x);
        assert(got>=0&&got<=1&&got<=previous+5e-7);
        max_abs=std::max(max_abs,std::abs(got-ref));
        max_rel=std::max(max_rel,std::abs(got-ref)/ref);
        previous=got;
    }
    assert(max_abs<5e-7&&max_rel<2e-5);
    assert(bt::pulse_decay(0)==1&&std::abs(bt::pulse_decay(1e-8)-std::exp(-1e-8))<1e-14);
    assert(bt::pulse_decay(17)==std::exp(-17.0));
    assert(bt::pulse_decay(100)==std::exp(-100.0));
    assert(bt::pulse_decay(std::numeric_limits<double>::infinity())==0);
    std::printf("A08_PULSE_DECAY_REFERENCE_PASS abs=%.9g rel=%.9g\n",max_abs,max_rel);
    std::puts("A08_BENCH_TRANSACTION_HOST_PASS");
}
