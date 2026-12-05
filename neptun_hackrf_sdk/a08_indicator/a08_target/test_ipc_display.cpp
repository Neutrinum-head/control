// SPDX-License-Identifier: GPL-2.0-or-later
#include "ipc_display.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_indicator;
using namespace neptun_indicator::ipc_display;
int main(){
    wire::IndicatorResult r{};
    r.profile=1;r.channel=2;r.sequence=3;r.end_ticks=99;r.ticks_per_second=1000;
    r.valid_mask=127;r.primary_count=30;r.secondary_count=5;r.primary_db10=-200;
    r.secondary_db10=-300;r.absolute_db10=-400;r.comparison_db10=5;r.tone_hz=440;r.quality=1;r.unit=1;
    Received v{};
    auto get=[&](bool ok=true,wire::Status status=wire::Status::Complete,Timing timing={true,99000}){
        return map(ok,status,r,1,2,7,2,timing,v);
    };
    assert(get()==Outcome::Ready&&v.view.record.row.primary==-200&&v.view.record.row.primary_count==30);
    assert(v.remote_ticks==99&&v.view.record.identity.end_us==99000);
    assert(get(false)==Outcome::Unavailable&&v.view.record.row.flags==0);
    assert(get(true,wire::Status::NoData)==Outcome::Unavailable);
    assert(get(true,wire::Status::DmaError)==Outcome::Unavailable);
    assert(get(true,wire::Status::Fault)==Outcome::Unavailable);
    assert(get(true,wire::Status::Complete,{})==Outcome::Invalid);
    r.channel=9;assert(get()==Outcome::Invalid);r.channel=2;
    r.sequence=2;assert(get()==Outcome::Invalid);r.sequence=3;
    r.unit=2;assert(get()==Outcome::Invalid);r.unit=3;
    r.quality=2;assert(get()==Outcome::Partial);r.quality=1;
    r.primary_count=61;assert(get()==Outcome::Invalid);r.primary_count=30;
    r.primary_db10=pv::zero_power;assert(get()==Outcome::Invalid);r.primary_db10=-200;
    r.valid_mask=16;assert(get()==Outcome::Invalid);
    r.valid_mask=1;assert(get()==Outcome::Ready&&v.view.record.row.secondary==pv::unavailable&&v.view.extra==0);
    r.valid_mask=64;r.tone_hz=0;assert(get()==Outcome::Invalid);
    r.valid_mask=127;r.tone_hz=440;
    uint8_t bytes[512]{};
    wire::SharedWindow window(bytes,sizeof bytes);
    wire::IndicatorClient client(window);wire::IndicatorProducer producer(window);
    assert(client.open(7)&&producer.open(7));
    wire::IndicatorRequest request{1,2,100,200},accepted{};
    assert(client.submit(request)&&producer.accept(accepted));
    assert(producer.complete(wire::Status::Complete,&r,true));
    wire::IndicatorResult got{};auto status=wire::Status::Fault;
    assert(client.collect(true,got,status));
    assert(map(true,status,got,1,2,client.identity().epoch,2,{true,99000},v)==Outcome::Ready);
    assert(v.view.record.row.primary==-200);
    assert(client.close(true)&&producer.close(true));
    std::puts("A08_IPC_DISPLAY_HOST_PASS MOCK_ONLY");
}
