// SPDX-License-Identifier: GPL-2.0-or-later
#include "ipc_display.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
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
    // Independent expected-field oracle: all validity masks and both units.
    channel_readout::Record compact{};
    for(unsigned unit:{1u,3u}){
        r.unit=unit;
        for(unsigned mask=0;mask<128;++mask){
            r.valid_mask=mask;
            const auto result=map_compact(true,wire::Status::Complete,r,1,2,7,2,{true,99000},compact);
            const bool ready=mask&&(!(mask&16)||(mask&1))&&(!(mask&32)||(mask&2));
            if(!ready){assert(result==Outcome::Invalid&&compact.quality()!=channel::Quality::Fresh&&compact.row.flags==0);continue;}
            assert(result==Outcome::Ready&&compact.end_us==99000&&compact.quality()==channel::Quality::Fresh);
            assert(compact.primary_unit==(unit==1?screen::Unit::Dbfs:screen::Unit::RelativeDb));
            assert(compact.row.primary==(mask&1?-200:pv::unavailable));
            assert(compact.row.secondary==(mask&2?-300:pv::unavailable));
            assert(compact.row.absolute==(mask&4?-400:pv::unavailable));
            assert(compact.comparison==(mask&8?5:pv::unavailable));
            assert(compact.row.primary_count==(mask&16?30:0)&&compact.row.secondary_count==(mask&32?5:0));
            assert(compact.tone_hz==(mask&64?440:0));
            assert(compact.row.flags==(pv::Fresh|(mask&16?pv::PrimaryBar:0)|(mask&32?pv::SecondaryBar:0)));
            assert(compact.extra==((mask&8?screen::ComparisonValid:0)|(mask&64?screen::ToneValid:0)));
        }
    }
    r.unit=1;r.valid_mask=127;
    std::puts("A08_COMPACT_CONTROLLER_MAP_HOST_PASS masks=256");
    // Use actual pinned CORE transport to establish the premise for the
    // internal checked path; arbitrary corrupt records never enter it.
    uint8_t checked_bytes[512]{};
    wire::SharedWindow checked_window(checked_bytes,sizeof checked_bytes);
    wire::IndicatorClient checked_client(checked_window);
    wire::IndicatorProducer checked_producer(checked_window);
    assert(checked_client.open(11)&&checked_producer.open(11));
    unsigned checked_cases=0;
    for(unsigned unit:{1u,2u,3u})for(unsigned mask=1;mask<128;++mask)
        for(unsigned quality:{1u,2u})for(unsigned variant=0;variant<8;++variant){
            auto input=r;input.unit=unit;input.valid_mask=mask;input.quality=quality;
            input.sequence=3;
            if(variant==1)input.primary_db10=pv::zero_power;
            if(variant==2)input.secondary_db10=pv::above_range;
            if(variant==3)input.absolute_db10=pv::below_range;
            if(variant==4)input.comparison_db10=pv::unavailable;
            if(variant==5)input.primary_count=61;
            if(variant==6)input.secondary_count=61;
            if(variant==7)input.tone_hz=0;
            wire::IndicatorRequest accepted{};
            assert(checked_client.submit({1,2,100,200})&&checked_producer.accept(accepted));
            assert(checked_producer.complete(wire::Status::Complete,&input,true));
            wire::IndicatorResult got{};auto status=wire::Status::Fault;
            assert(checked_client.collect(true,got,status)&&status==wire::Status::Complete);
            for(unsigned fault=0;fault<6;++fault){
                const uint64_t profile=fault==1?9:1,channel=fault==2?9:2;
                const uint64_t epoch=fault==3?0:11,previous=fault==4?3:2;
                const Timing timing{fault!=5,99000};
                channel_readout::Record a{},b{};
                // Poison every named field by projecting a valid maximal mask.
                assert(map_compact(true,wire::Status::Complete,r,1,2,11,2,{true,1},a)==Outcome::Ready);
                b=a;
                const auto expected=map_compact(true,status,got,profile,channel,epoch,previous,timing,a);
                const auto actual=detail::map_payload<true>(status,got,profile,channel,epoch,previous,timing,b);
                assert(actual==expected);
                if(actual!=Outcome::Ready)b=channel_readout::empty();
                assert(a.end_us==b.end_us&&a.quality_code==b.quality_code&&a.primary_unit==b.primary_unit&&a.extra==b.extra&&
                       a.row.primary==b.row.primary&&a.row.secondary==b.row.secondary&&a.row.absolute==b.row.absolute&&
                       a.row.primary_count==b.row.primary_count&&a.row.secondary_count==b.row.secondary_count&&
                       a.row.flags==b.row.flags&&a.comparison==b.comparison&&a.tone_hz==b.tone_hz);
                ++checked_cases;
            }
        }
    assert(checked_client.close(true)&&checked_producer.close(true));
    std::printf("A09_CORE_CHECKED_PROJECTION_HOST_PASS cases=%u\n",checked_cases);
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
