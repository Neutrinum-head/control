// SPDX-License-Identifier: GPL-2.0-or-later
#include "native_fp32.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace neptun_indicator;
namespace f=native_fp32;
namespace bt=bench_transaction;
namespace w=neptun_ipc;
int main(){
    unsigned checks=0;
    for(auto mode:{channel::Mode::Manual,channel::Mode::Auto,channel::Mode::Guard}){
        channel::Settings cfg{};
        cfg.profile_generation=7;cfg.id=9;cfg.range={99900000,100100000};cfg.max_age_us=1000000;
        cfg.mode=mode;cfg.audio=true;cfg.tone_scale.squelch=-150;
        target_state::NativeState exact;
        f::State fast;
        assert(exact.configure(cfg,0,7000000000LL)&&exact.set_running(true));
        assert(fast.configure(cfg,0,7000000000LL)&&fast.set_running(true));
        if(mode==channel::Mode::Guard)assert(exact.begin_reference()&&fast.begin_reference());
        uint8_t a[512]{},b[512]{};
        w::SharedWindow wa(a,512),wb(b,512);
        w::IndicatorClient ca(wa),cb(wb);w::IndicatorProducer pa(wa),pb(wb);
        assert(ca.open(7)&&cb.open(7)&&pa.open(7)&&pb.open(7));
        uint64_t sa=0,sb=0;
        bt::PulseMemory old_pulse;f::Pulse new_pulse;
        visit_average::Average oa,na;
        for(unsigned k=1;k<=4096;++k){
            if(k==65&&mode==channel::Mode::Guard)assert(exact.freeze_reference()&&fast.freeze_reference());
            const w::IndicatorRequest request{7,9,99900000,100100000};
            assert(ca.submit(request)&&cb.submit(request));
            w::IndicatorRequest ra{},rb{};assert(pa.accept(ra)&&pb.accept(rb));
            auto acquire=[&](fractional_moments::Block& v){
                const uint32_t x=1024u+k%2048u,y=x+(k%31u)*64u;
                v.count=2048;v.sum_envelope=(x+y)*1024u;
                v.peak_power=y*y;v.sum_power=v.sum_envelope_squared=(uint64_t(x)*x+uint64_t(y)*y)*1024u;
                if(k%257u==0)v.rail_count=1;
                return k%127u==0?bt::Capture::NoData:bt::Capture::Complete;
            };
            const auto stamp=[&](){return bt::Stamp{true,k*20u,uint64_t(k)*20000u,1000};};
            bt::Context x{true,k<65,20000000,&old_pulse,nullptr,20000000};
            f::Context y{true,k<65,20000000,&new_pulse,nullptr,20000000};
            if(mode==channel::Mode::Manual){x.average=&oa;x.average_depth=4;y.average=&na;y.average_depth=4;}
            assert((bt::serve_accepted<true,fractional_moments::Block,true>(pa,ra,exact,sa,x,acquire,stamp)));
            assert(f::serve_accepted(pb,rb,fast,sb,y,acquire,stamp));
            w::Status as=w::Status::Fault,bs=as;w::IndicatorResult ar{},br{};
            assert(ca.collect(true,ar,as)&&cb.collect(true,br,bs)&&as==bs&&sa==sb);
            if(as==w::Status::Complete){
                assert(ar.profile==br.profile&&ar.channel==br.channel&&ar.sequence==br.sequence&&
                       ar.end_ticks==br.end_ticks&&ar.unit==br.unit&&ar.valid_mask==br.valid_mask);
                if(ar.valid_mask&1u)assert(std::abs(int(ar.primary_db10)-br.primary_db10)<=1);
                if(ar.valid_mask&2u)assert(std::abs(int(ar.secondary_db10)-br.secondary_db10)<=1);
                if(ar.valid_mask&4u)assert(std::abs(int(ar.absolute_db10)-br.absolute_db10)<=1);
                if(ar.valid_mask&8u)assert(std::abs(int(ar.comparison_db10)-br.comparison_db10)<=1);
                if(ar.valid_mask&16u)assert(std::abs(int(ar.primary_count)-int(br.primary_count))<=1);
                if(ar.valid_mask&32u)assert(std::abs(int(ar.secondary_count)-int(br.secondary_count))<=1);
                if(ar.valid_mask&64u)assert(std::abs(int(ar.tone_hz)-br.tone_hz)<=2);
            }
            ++checks;
        }
        assert(ca.close(true)&&cb.close(true)&&pa.close(true)&&pb.close(true));
    }
    std::printf("A09_NATIVE_FP32_WIRE_DIFFERENTIAL_PASS cases=%u\n",checks);
}
