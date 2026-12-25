// SPDX-License-Identifier: GPL-2.0-or-later
#include "bench_transaction.hpp"
#include "ipc_display.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_indicator;
namespace bt=bench_transaction;
int main(){
    for(uint32_t count=1;count<=fractional_moments::max_count;++count)
        assert(compact_math::bits(double(count)*65536.0)==compact_math::bits(double(count*65536u)));
    std::puts("A09_Q16_DENOMINATOR_EXACT_HOST_PASS cases=16384");
    // Independent rolling-window oracle: expiry, depth and exact counts.
    unsigned average_checks=0;
    for(unsigned depth:{1u,2u,4u,8u}){
        visit_average::Average a;
        for(unsigned k=0;k<4096;++k){
            const uint64_t now=uint64_t(k)*17u;
            const uint32_t count=2048;
            const uint64_t power=uint64_t(k)*65536u;
            visit_average::Result got{};
            assert(a.push(power,count,depth,now,51,got));
            uint64_t expected=0;unsigned n=0;
            for(unsigned back=0;back<depth&&back<=k&&back*17<=51;++back){
                expected+=uint64_t(k-back)*65536u;++n;
            }
            assert(got.power==expected&&got.count==count*n);++average_checks;
        }
        visit_average::Result got{};
        assert(a.push(0,1,depth,0,51,got)&&got.count==1&&!got.power);
        assert(!a.push(0,0,depth,1,51,got));
        assert(a.push(7,1,depth,2,51,got)&&got.power==7&&got.count==1);
    }
    for(unsigned average=0;average<4;++average){
        band_plan::Config rf{0,0,uint8_t(average)};
        assert(band_plan::visit_blocks(rf,band_plan::fast_visit(true,10,20,10,20))==1);
        assert(band_plan::visit_blocks(rf,band_plan::fast_visit(false,10,20,10,20))==(1u<<average));
        assert(band_plan::visit_blocks(rf,band_plan::fast_visit(true,10,20,10,15))==(1u<<average));
    }
    std::printf("A09_VISIT_AVERAGE_HOST_PASS cases=%u\n",average_checks);
    for(uint32_t count=1;count<=fractional_moments::max_count;++count)
        assert(compact_math::bits(target_state::q16_denominator(double(count*256u)))==
               compact_math::bits(double(count*65536u)));
    std::puts("A09_HARMONY_SHARED_NORMALIZATION_HOST_PASS cases=16384");
    for(uint32_t count=1;count<=fractional_moments::max_count;++count){
        fractional_moments::Block b{};
        b.count=count;
        for(uint32_t v:{0u,1u,127u,32768u}){
            b.sum_power=uint64_t(v)*count*65536u;
            b.sum_envelope=uint32_t(v)*count/32u;
            const double q8=double(count*256u);
            const auto levels=target_state::finite_levels(b,q8);
            assert(compact_math::bits(levels.raw)==compact_math::bits(double(b.sum_power)/double(count*65536u)));
            assert(compact_math::bits(levels.envelope)==compact_math::bits(double(b.sum_envelope)/q8));
        }
    }
    std::puts("A09_HARMONY_FULL_LEVELS_HOST_PASS cases=65536");
    uint8_t shared[512]{};
    neptun_ipc::SharedWindow window(shared,sizeof shared);
    neptun_ipc::IndicatorClient client(window);
    neptun_ipc::IndicatorProducer producer(window);
    channel::Settings cfg{};
    cfg.profile_generation=7;cfg.id=9;cfg.range={99900000,100100000};cfg.max_age_us=1000000;
    cfg.audio=true;
    // The rolling AVG must not change the instantaneous ACT or represent
    // past observations as current capture samples. Exercise the actual
    // native state with an independently constructed two-level block.
    {
        auto manual=cfg;manual.audio=false;manual.mode=channel::Mode::Manual;
        target_state::NativeState current,rolling;
        assert(current.configure(manual,0,7000000000LL)&&current.set_running(true));
        assert(rolling.configure(manual,0,7000000000LL)&&rolling.set_running(true));
        target_state::FractionalMeasurement m{};
        m.ticket=current.ticket();m.sequence=1;m.end_us=1000;m.observed_seconds=0.001;
        auto& b=m.moments;b.count=2048;b.sum_power=uint64_t(16*16+32*32)*1024u*65536u;
        b.sum_envelope=(16u+32u)*1024u*256u;b.sum_envelope_squared=b.sum_power;
        b.peak_power=32u*32u*65536u;
        assert(fractional_moments::valid(b));
        assert(current.accept_finite(m)==channel::Publish::Accepted);
        m.ticket=rolling.ticket();m.average_count=4096;
        m.average_power=b.sum_power+uint64_t(16*16)*2048u*65536u;
        assert(rolling.accept_finite(m)==channel::Publish::Accepted);
        const auto a=current.snapshot(1000),r=rolling.snapshot(1000);
        assert(a.avg.valid&&r.avg.valid&&a.act.valid&&r.act.valid);
        assert(compact_math::bits(a.avg.db)==compact_math::bits(compact_math::dbfs(640.0).db));
        assert(compact_math::bits(r.avg.db)==compact_math::bits(compact_math::dbfs(448.0).db));
        assert(compact_math::bits(a.act.db)==compact_math::bits(r.act.db));
        assert(a.act_bar.valid==r.act_bar.valid&&a.act_bar.lit==r.act_bar.lit);
        m.sequence=2;m.average_power=b.sum_power-1;
        assert(rolling.accept_finite(m)==channel::Publish::InvalidMeasurement);
        std::puts("A09_NATIVE_ROLLING_AVG_CURRENT_ACT_TEST_PASS");
    }
    target_state::State state;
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
    target_state::State wide_state;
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
    // A prior real burst followed by zero-power observations must not
    // manufacture hundreds of dB from its decaying historical peak.
    auto tail_cfg=cfg;tail_cfg.peak.hold=0.05;tail_cfg.peak.release=0.1;
    bounded::Block zero{};zero.count=2048;assert(bounded::valid(zero));
    const auto initial_peak=memory.update(burst,1000,tail_cfg);
    assert(initial_peak>0);
    assert(memory.update(zero,21000,tail_cfg)==initial_peak);
    assert(memory.update(zero,121000,tail_cfg)>0);
    for(unsigned k=2;k<=40;++k)memory.update(zero,21000+100000u*k,tail_cfg);
    assert(memory.held==0);
    assert(memory.update(zero,4121000,tail_cfg)==0);
    // The shared cutoff is strictly below the smallest possible Q4
    // mean quantum. Verify the binary64 threshold and hold protection.
    assert(compact_math::bits(0x1p-22)==0x3e90000000000000ULL);
    assert(0x1p-22<1.0/(16.0*bounded::max_count));
    assert(0x1p-22==1.0/(256.0*fractional_moments::max_count));
    bt::PulseMemory tiny{0x1p-23,1000,1000,true};
    assert(tiny.update(zero,21000,tail_cfg)==0x1p-23);
    assert(tiny.update(zero,121000,tail_cfg)==0);
    const auto no_level=compact_math::dbfs(memory.held);
    assert(no_level.valid&&std::isinf(no_level.db)&&no_level.db<0);
    assert(memory.update(burst,4221000,tail_cfg)==initial_peak);
    memory.reset();
    std::puts("A09_ACT_ZERO_TAIL_HOST_PASS");
    // Independent exact weak constant envelope: 1/16 ADC, power 1/256.
    // Native wire must preserve absolute AVG, with zero ACT for CW.
    {
        namespace fm=fractional_moments;
        uint8_t bytes[512]{};
        neptun_ipc::SharedWindow ww(bytes,sizeof bytes);
        neptun_ipc::IndicatorClient cc(ww);neptun_ipc::IndicatorProducer pp(ww);
        target_state::State st;
        assert(st.configure(cfg,0,7000000000LL)&&st.set_running(true));
        assert(cc.open(1)&&pp.open(1)&&cc.submit(request));
        neptun_ipc::IndicatorRequest accepted{};
        assert(pp.accept(accepted));
        uint64_t seq=0;
        bt::PulseMemory pulse_memory;
        auto acquire_fraction=[](fm::Block& x){
            x={2048u*256u,2048u*256u,2048u,2048u*16u,0,256u};
            assert(fm::valid(x));return bt::Capture::Complete;
        };
        assert((bt::serve_accepted<true,fm::Block>(pp,accepted,st,seq,
            {true,false,20000000,&pulse_memory},acquire_fraction,clock)));
        neptun_ipc::IndicatorResult got{};neptun_ipc::Status status=neptun_ipc::Status::Fault;
        assert(cc.collect(true,got,status)&&status==neptun_ipc::Status::Complete);
        assert((got.valid_mask&5u)==5u&&!(got.valid_mask&2u));
        assert(got.primary_db10==presentation::decimal_db(true,10*std::log10((1.0/256)/full_scale_power)));
        assert(got.absolute_db10==got.primary_db10);
        assert(st.accepted_envelope()==1.0/16&&st.accepted_activity_amplitude()==0);
        std::puts("A09_FRACTIONAL_TRANSACTION_HOST_PASS");
    }
    // Replay identical fractional measurements through the old and
    // combined native transaction engines. Compare exact complete wire
    // payloads and pulse history, across all modes and failure/recovery.
    {
        namespace fm=fractional_moments;
        auto replay=[&](auto make_state){
        unsigned checks=0;
        for(bool audio:{true,false})
        for(auto mode:{channel::Mode::Manual,channel::Mode::Auto,channel::Mode::Guard}){
            auto config=cfg;config.mode=mode;config.audio=audio;config.peak.hold=0.05;config.peak.release=0.1;
            uint8_t old_bytes[512]{},new_bytes[512]{};
            neptun_ipc::SharedWindow ow(old_bytes,sizeof old_bytes),nw(new_bytes,sizeof new_bytes);
            neptun_ipc::IndicatorClient oc(ow),nc(nw);
            neptun_ipc::IndicatorProducer op(ow),np(nw);
            target_state::State old_state;
            auto new_state=make_state();
            assert(old_state.configure(config,0,7000000000LL)&&new_state.configure(config,0,7000000000LL));
            assert(old_state.set_running(true)&&new_state.set_running(true));
            if(mode==channel::Mode::Guard)assert(old_state.begin_reference()&&new_state.begin_reference());
            assert(oc.open(1)&&nc.open(1)&&op.open(1)&&np.open(1));
            bt::PulseMemory old_peak,new_peak;
            uint64_t os=0,ns=0;
            uint32_t random=0x56f9a211u;
            for(unsigned k=1;k<=2048;++k){
                if(k==64&&mode==channel::Mode::Guard)assert(old_state.freeze_reference()==new_state.freeze_reference());
                fm::Block sample{};
                sample.count=1+(k%256);
                for(unsigned j=0;j<sample.count;++j){
                    random=1664525u*random+1013904223u;
                    uint32_t e=(random>>16)%fm::max_env;
                    if(k%17==0)e=0;else if(k%13==0)e=16;else if(k%11==0)e=j==0?24000:0;
                    const uint32_t power=e*e;
                    if(power>fm::max_power)e=0;
                    const uint32_t p=e*e;
                    sample.sum_envelope+=e;sample.sum_envelope_squared+=p;sample.sum_power+=p;
                    sample.peak_power=std::max(sample.peak_power,p);
                }
                if(k%29==0)sample.rail_count=1;
                assert(fm::valid(sample));
                const auto capture=[&](fm::Block& out){
                    out=sample;return k%31==0?bt::Capture::NoData:k%37==0?bt::Capture::DmaError:bt::Capture::Complete;
                };
                const auto time=[&](){return bt::stamp_milliseconds(uint64_t(k)*23+(k/97)*2000);};
                assert(oc.submit(request)&&nc.submit(request));
                neptun_ipc::IndicatorRequest a{},b{};
                assert(op.accept(a)&&np.accept(b));
                const bool background=k%7!=0;
                const bool r1=bt::serve_accepted<true,fm::Block>(op,a,old_state,os,{true,background,20000000,&old_peak},capture,time);
                const bool r2=bt::serve_accepted<true,fm::Block,true>(np,b,new_state,ns,{true,background,20000000,&new_peak},capture,time);
                assert(r1&&r2&&os==ns);
                neptun_ipc::IndicatorResult x{},y{};
                neptun_ipc::Status xs=neptun_ipc::Status::Fault,ys=xs;
                assert(oc.collect(true,x,xs)&&nc.collect(true,y,ys)&&xs==ys);
                if(xs==neptun_ipc::Status::Complete){
                    uint8_t xb[68],yb[68];
                    assert(neptun_ipc::pack_result(xb,x)&&neptun_ipc::pack_result(yb,y));
                    // Same accepted envelope in both finite owners.
                    assert(compact_math::bits(old_state.accepted_envelope())==
                           compact_math::bits(new_state.accepted_envelope()));
#if !defined(NEPTUN_A09_FAST_INDICATION) && !defined(NEPTUN_A09_COMMON_ENERGY) && !defined(NEPTUN_A09_LINEAR_ACT_FP32)
                    assert(compact_math::bits(old_state.accepted_activity_amplitude())==
                           compact_math::bits(new_state.accepted_activity_amplitude()));
#endif
#if defined(NEPTUN_A09_FAST_INDICATION)
                    // The exact old route above is independent. Only the
                    // approved display quantities have a numeric tolerance.
                    assert(x.profile==y.profile&&x.channel==y.channel&&x.sequence==y.sequence&&
                           x.end_ticks==y.end_ticks&&x.ticks_per_second==y.ticks_per_second&&
                           x.quality==y.quality&&x.unit==y.unit&&x.valid_mask==y.valid_mask);
                    assert(x.comparison_db10==y.comparison_db10);
                    assert(std::abs(int(x.primary_db10)-int(y.primary_db10))<=1);
                    assert(std::abs(int(x.absolute_db10)-int(y.absolute_db10))<=1);
                    assert(std::abs(int(x.secondary_db10)-int(y.secondary_db10))<=1);
                    assert(std::abs(int(x.primary_count)-int(y.primary_count))<=3);
                    assert(std::abs(int(x.secondary_count)-int(y.secondary_count))<=3);
                    assert(std::abs(int(x.tone_hz)-int(y.tone_hz))<=1+int(x.tone_hz/100u));
#elif defined(NEPTUN_A09_COMMON_ENERGY)
                    // Functional precision only in the visual and
                    // audio projection. Keep measurement, all validity
                    // bits, comparison and exact pulse history intact.
                    assert(x.profile==y.profile&&x.channel==y.channel&&x.sequence==y.sequence&&
                           x.end_ticks==y.end_ticks&&x.ticks_per_second==y.ticks_per_second&&
                           x.quality==y.quality&&x.unit==y.unit&&x.valid_mask==y.valid_mask&&
                           x.primary_db10==y.primary_db10&&x.absolute_db10==y.absolute_db10&&
                           x.comparison_db10==y.comparison_db10);
                    assert(std::abs(int(x.primary_count)-int(y.primary_count))<=1);
                    assert(std::abs(int(x.secondary_db10)-int(y.secondary_db10))<=1);
                    assert(std::abs(int(x.secondary_count)-int(y.secondary_count))<=1);
                    assert(std::abs(int(x.tone_hz)-int(y.tone_hz))<=1);
#elif defined(NEPTUN_A09_LINEAR_ACT_FP32)
                    // Only ACT display may differ. Every other field and
                    // the independent pulse history remain exact.
                    assert(x.profile==y.profile&&x.channel==y.channel&&x.sequence==y.sequence&&
                           x.end_ticks==y.end_ticks&&x.ticks_per_second==y.ticks_per_second&&
                           x.quality==y.quality&&x.unit==y.unit&&x.valid_mask==y.valid_mask&&
                           x.primary_db10==y.primary_db10&&x.absolute_db10==y.absolute_db10&&
                           x.comparison_db10==y.comparison_db10&&x.primary_count==y.primary_count&&
                           x.tone_hz==y.tone_hz);
                    assert(std::abs(int(x.secondary_db10)-int(y.secondary_db10))<=1);
                    assert(std::abs(int(x.secondary_count)-int(y.secondary_count))<=3);
#else
                    assert(!std::memcmp(xb,yb,sizeof xb));
#endif
                }
#if defined(NEPTUN_A09_FAST_INDICATION)
                assert(old_peak.valid==new_peak.valid&&old_peak.last_us==new_peak.last_us);
                assert(std::abs(old_peak.held-new_peak.held)<=1e-8+2e-4*std::abs(old_peak.held));
#else
                assert(compact_math::bits(old_peak.held)==compact_math::bits(new_peak.held)&&
                    old_peak.valid==new_peak.valid&&old_peak.peak_us==new_peak.peak_us&&old_peak.last_us==new_peak.last_us);
#endif
                ++checks;
            }
        }
#if defined(NEPTUN_A09_FAST_INDICATION)
        std::printf("A09_FAST_INDICATION_WIRE_HOST_PASS cases=%u\n",checks);
#else
        std::printf("A09_COMBINED_ACT_WIRE_HOST_PASS cases=%u\n",checks);
#endif
        return checks;
        };
        // Retain the prior replay, then independently exercise the exact
        // concrete class instantiated by native_processor.cpp.
        const unsigned reference=replay([](){return target_state::State{};});
        const unsigned native=replay([](){return target_state::NativeState{};});
        assert(reference==native&&native==6u*2048u);
        std::printf("A09_NATIVE_FINITE_STATE_HOST_PASS cases=%u state=%zu native=%zu\n",
                    native,sizeof(target_state::State),sizeof(target_state::NativeState));
    }
#if defined(NEPTUN_A09_LINEAR_ACT)
    {
        unsigned long long checks=0;
        uint64_t random=1234567;
        auto check=[&](double a,double p){
            const auto x=compact_math::dbfs(a*a),y=compact_math::dbfs(p*p);
            const auto ref=y.valid&&(!x.valid||y.db>x.db)?y:x;
            const auto exact=bt::linear_activity(a,p,0.01);
            assert(exact.valid==ref.valid&&compact_math::bits(exact.db)==compact_math::bits(ref.db));
            const auto candidate=bt::linear_activity(a,p,0.1);
            assert(candidate.valid==ref.valid);
#if defined(NEPTUN_A09_LINEAR_ACT_FP32)
            if(std::isfinite(ref.db))assert(std::abs(candidate.db-ref.db)<0.009);
            else
#endif
                assert(compact_math::bits(candidate.db)==compact_math::bits(ref.db));
            ++checks;
        };
        for(int e=-48;e<=6;++e)for(unsigned i=0;i<16384;++i){
            random=random*6364136223846793005ULL+1;
            const uint64_t u=(uint64_t(e+1023)<<52)|(random&0xfffffffffffffULL);
            const double a=compact_math::number(u);
            for(int delta:{-4097,-4096,-1,0,1,4096,4097})check(a,compact_math::number(u+delta));
            random=random*6364136223846793005ULL+1;
            check(a,compact_math::number((uint64_t((random%55)+975)<<52)|(random&0xfffffffffffffULL)));
            check(a,0);
        }
        check(0,0);check(181,181);
        std::printf("A09_LINEAR_ACT_HOST_PASS checks=%llu\n",checks);
    }
#endif
#if defined(NEPTUN_A09_COMMON_ENERGY)
    {
        // Actual production helpers vs independent sqrt/log and exact
        // compact reference. Retain all original reference runs.
        uint64_t rng=0x235aa1;unsigned checks=0,bar_checks=0;
        double worst=0;
        auto next=[&](){rng=rng*6364136223846793005ULL+1;return rng;};
        auto check=[&](uint64_t v,uint32_t n,double pulse){
            const double den=256.0*n,sd=std::sqrt(double(v))/den;
            const auto ref=compact_math::dbfs(std::max(sd*sd,pulse*pulse));
            const float power=compact_math::activity_power(v,n);
            const auto got=bt::energy_activity(double(std::sqrt(power)),pulse,power,true,1.0/60);
            assert(got.valid==ref.valid);
            if(std::isfinite(ref.db)){
                const double err=std::abs(got.db-ref.db);
                worst=std::max(worst,err);assert(err<1.0/120.0);
                assert(std::abs(int(bt::decimal_db_native(true,got.db))-
                                int(bt::decimal_db_native(true,ref.db)))<=1);
                for(double step:{1.0/60,0.1,0.25,0.5,1.0,2.0,2.05}){
                    const double lo=std::clamp(ref.db-(double(next()%60)+0.5)*step,-120.0,3.0-60*step);
                    const Scale scale{lo,step,0,60};
                    const auto a=target_state::led_configured(ref,scale);
                    const auto projection=target_state::VisualScale::prepare(scale);
                    const auto b=projection.project(got,scale);
                    assert(a.valid==b.valid&&std::abs(int(a.lit)-int(b.lit))<=1);
                    if(projection.inverse){
                        const double x=std::clamp((ref.db-lo)/step,0.0,60.0);
                        const float y=std::clamp((float(got.db)-projection.low)*projection.inverse,0.0f,60.0f);
                        assert(std::abs(double(y)-x)<0.5);
                    }
                    ++bar_checks;
                }
            }else assert(compact_math::bits(got.db)==compact_math::bits(ref.db));
            const auto fallback=bt::energy_activity(sd,pulse,power,false,0.001);
            const auto old=bt::linear_activity(sd,pulse,0.001);
            assert(fallback.valid==old.valid&&compact_math::bits(fallback.db)==compact_math::bits(old.db));
            ++checks;
        };
        for(unsigned k=0;k<1000000;++k){
            const uint32_t n=1+next()%16384;
            const uint64_t maxv=uint64_t(n)*n*46341u*46341u,v=next()%(maxv+1);
            const double sd=std::sqrt(double(v))/(256.0*n);
            const double pulse=k%5==0?0:k%5==1?sd:k%5==2?std::nextafter(sd,INFINITY):
                k%5==3?std::nextafter(sd,0.0):double(next()%46342)/256.0;
            check(v,n,pulse);
        }
        for(uint32_t n:{1u,2u,16383u,16384u})for(unsigned e=0;e<59;++e){
            const uint64_t maxv=uint64_t(n)*n*46341u*46341u,v=uint64_t(1)<<e;
            if(v<=maxv){check(v,n,0);check(v-1,n,0);if(v<maxv)check(v+1,n,0);}
        }
        for(double p:{0.,0x1p-70,0x1p-50,0x1p-22,1.,181.})check(0,16384,p);
        std::printf("A09_COMMON_ENERGY_HOST_PASS checks=%u bars=%u max_db=%.9g\n",checks,bar_checks,worst);
        // Compare the actual prepared audio path against the unchanged
        // exact implementation, including wire rounding and squelch.
        double max_tone_error=0;
        unsigned tone_checks=0;
        auto tone_check=[&](const ToneConfig& c,Level level){
            const auto e=compact_math::tone_endpoints(c);
            const auto prepared=target_state::VisualTone::prepare(c,e);
            const auto ref=compact_math::tone_configured(level,c,e);
            const auto got=prepared.project(level,c,e);
            assert(ref.audible==got.audible);
            if(ref.audible){
                if(!prepared.inverse)assert(compact_math::bits(got.hz)==compact_math::bits(ref.hz));
                else{
                    const double err=std::abs(ref.hz-got.hz);
                    max_tone_error=std::max(max_tone_error,err);
                    assert(err<0.25&&std::abs(int(std::round(ref.hz))-int(std::round(got.hz)))<=1);
                    assert(got.hz>=1&&got.hz<=65535);
                }
            }
            ++tone_checks;
        };
        for(unsigned k=0;k<1000000;++k){
            const double lo=-120.+double(next()%10001)/100.;
            const double hi=lo+20.+double(next()%10001)/100.;
            const double minhz=2.+next()%32000,maxhz=minhz+next()%uint64_t(65534-minhz+1);
            const double db=lo-5.+(hi-lo+10)*double(next()%1000001)/1000000.;
            const ToneConfig c{lo,hi,minhz,maxhz,lo-10};
            tone_check(c,{true,db});
        }
        const ToneConfig c{-120,0,2,65534,-90};
        for(Level v: {Level{},Level{true,-INFINITY},Level{true,NAN},
                     Level{true,std::nextafter(-90.0,-INFINITY)},Level{true,-90},
                     Level{true,std::nextafter(-90.0,INFINITY)},Level{true,1e300}})
            tone_check(c,v);
        tone_check({-1,0,1,65535,-10},{true,-0.5});
        const Scale narrow{-100,0.001,0,60};
        for(Level v:{Level{},Level{true,-INFINITY},Level{true,-99.975},Level{true,1e300}}){
            const auto a=target_state::led_configured(v,narrow);
            const auto b=target_state::VisualScale::prepare(narrow).project(v,narrow);
            assert(a.valid==b.valid&&a.lit==b.lit);
        }
        std::printf("A09_VISUAL_TONE_HOST_PASS checks=%u max_hz=%.9g\n",tone_checks,max_tone_error);
    }
#endif
    // Independent scalar-domain oracles, in both the reference and fast
    // build. No loss of the original exact-reference suite.
    {
        unsigned checks=0;double worst=0;
        uint64_t random=123456789;
        for(int e=-100;e<=15;++e)for(unsigned i=0;i<8192;++i){
            random=random*6364136223846793005ULL+1;
            const uint64_t u=(uint64_t(e+1023)<<52)|(random&0xfffffffffffffULL);
            const double p=compact_math::number(u);
            const double error=std::abs(double(compact_math::indicator_dbfs_normal(u))-10*std::log10(p/full_scale_power));
            worst=std::max(worst,error);assert(error<0.009);++checks;
        }
        for(unsigned i=0;i<524288;++i){
            random=random*6364136223846793005ULL+1;
            const double r=std::sqrt(double(random));
            if(r>0)assert(std::abs(double(compact_math::indicator_root(random))/r-1)<2e-7);
            const uint32_t count=1+uint32_t(random%16384),power=uint32_t((random>>17)&0x7fffffffu);
            const uint32_t sum=uint32_t((random>>31)%(uint64_t(count)*46341+1));
            const long double reference=std::max(0.L,std::sqrt(static_cast<long double>(power))/256-sum/(256.L*count));
            const double got=compact_math::indicator_pulse_excess(power,count,sum);
            if(reference>0)assert(std::abs(double(got/reference-1))<3e-6);
            else assert(got==0);
            checks+=2;
        }
        for(unsigned count:{1u,2u,16384u})for(unsigned amp:{0u,1u,16u,256u,16384u,46340u}){
            assert(compact_math::indicator_pulse_excess(amp*amp,count,amp*count)==0);++checks;
        }
        const auto zero=compact_math::indicator_dbfs(0,0.1);
        assert(zero.valid&&std::isinf(zero.db)&&zero.db<0);
        assert(!compact_math::indicator_dbfs(-1,0.1).valid);
        assert(!compact_math::indicator_dbfs(std::numeric_limits<double>::quiet_NaN(),0.1).valid);
        for(double p:{0x1p-40,0.5,1.,16384.,32768.})
            assert(compact_math::bits(compact_math::indicator_dbfs(p,0.01).db)==
                   compact_math::bits(compact_math::dbfs(p).db));
        std::printf("A09_INDICATION_SCALAR_HOST_PASS cases=%u max_db=%.9g\n",checks,worst);
    }
#if defined(NEPTUN_A09_FAST_INDICATION)
    {
        // Independent irregular wall-clock observations, six independent
        // histories, same physical hold and release parameters.
        auto cfg_fast=cfg;cfg_fast.peak.hold=0.5;cfg_fast.peak.release=0.1;
        cfg_fast.max_age_us=10000000;
        bt::PulseMemory states[6]{};
        for(unsigned ch=0;ch<6;++ch)
            assert(states[ch].update_excess<true>(double(20+ch),1000,cfg_fast)==20+ch);
        for(unsigned ch=0;ch<6;++ch){
            assert(states[ch].update_excess<true>(0,501000,cfg_fast)==20+ch);
            const auto v=states[ch].update_excess<true>(0,601000,cfg_fast);
            assert(v>0&&v<20+ch&&std::abs(v/(double(20+ch)*std::exp(-1.0))-1)<3e-6);
            const auto w=states[ch].update_excess<true>(0,823000,cfg_fast);
            assert(w<v&&std::abs(w/(double(20+ch)*std::exp(-3.22))-1)<1e-5);
            assert(states[ch].update_excess<true>(90,824000,cfg_fast)==90);
            assert(states[ch].peak_us==824000&&states[ch].last_us==824000);
            assert(states[ch].update_excess<true>(0,11000000,cfg_fast)==0);
        }
        std::puts("A09_FAST_INDICATION_ATTACK_HOLD_RELEASE_HOST_PASS channels=6");
    }
#endif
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
    assert(neptun_indicator::compact_math::bits(neptun_indicator::compact_math::exp(0.0))==neptun_indicator::compact_math::bits(1.0));
    assert(neptun_indicator::compact_math::bits(neptun_indicator::compact_math::exp(-0.0))==neptun_indicator::compact_math::bits(1.0));
    assert(std::abs(bt::pulse_decay(17)/std::exp(-17.0)-1)<2e-12);
    assert(std::abs(bt::pulse_decay(100)/std::exp(-100.0)-1)<2e-12);
    assert(bt::pulse_decay(std::numeric_limits<double>::infinity())==0);
    std::printf("A08_PULSE_DECAY_REFERENCE_PASS abs=%.9g rel=%.9g\n",max_abs,max_rel);
    namespace cm=compact_math;
    // Reproduce the exact #674/#675 failing operands. The source contract
    // requires two separate IEEE binary64 roundings, not fused FMA.
    // Explicit FMA is an independent negative control, not a tolerance.
    {
        const double target=0x1.4eaa82ba8f8d8p-931;
        const double held=0x1.7b8688a2b501ap-927;
        const double elapsed=0x1.aafcbd556084ap+0;
        const double tau=0x1.0f1ca1231f3c6p+27;
        const double factor=cm::exp(-elapsed/tau);
        const double delta=held-target;
        volatile double product=delta*factor;
        const double separate=target+product;
        const double fused=std::fma(delta,factor,target);
        assert(cm::bits(factor)==0x3feffffff9b3409eULL);
        assert(cm::bits(separate)==0x0607b86885c1bb48ULL);
        assert(cm::bits(fused)==0x0607b86885c1bb49ULL);
        assert(cm::bits(cm::decay_toward(target,held,elapsed,tau))==cm::bits(separate));
        std::printf("A09_HOLD_673_ROUNDING_REGRESSION_PASS separate=%a fused=%a\n",separate,fused);
    }
    // HOLD optimization must match the previous full expression, not
    // merely return held; include both zeros and actual release intervals.
    {
        uint64_t rng=0x9de23798634e0a12ULL;
        auto next=[&](){rng=rng*6364136223846793005ULL+1;return rng;};
        unsigned checks=0;
        auto check=[&](double target,double held,double elapsed,double tau){
            const double reference=target+(held-target)*cm::exp(-elapsed/tau);
            const double candidate=cm::decay_toward(target,held,elapsed,tau);
            if(cm::bits(candidate)!=cm::bits(reference)){
                // #673 failure must print exact operands before abort.
                // No tolerance, skip, retry or replacement of the oracle.
                std::fprintf(stderr,"A09_HOLD_MISMATCH case=%u compiler=%s target=%a held=%a elapsed=%a tau=%a ref=%a got=%a ref_bits=%016llx got_bits=%016llx\n",
                    checks,__VERSION__,target,held,elapsed,tau,reference,candidate,
                    static_cast<unsigned long long>(cm::bits(reference)),
                    static_cast<unsigned long long>(cm::bits(candidate)));
                std::fflush(stderr);
            }
            assert(cm::bits(candidate)==cm::bits(reference));++checks;
        };
        for(unsigned i=0;i<65536;++i){
            const double a=std::min(181.0,cm::number((uint64_t(next()%1031)<<52)|(next()&0xfffffffffffffULL)));
            const double b=std::min(181.0,cm::number((uint64_t(next()%1031)<<52)|(next()&0xfffffffffffffULL)));
            const double tau=cm::number((uint64_t(1+next()%2046)<<52)|(next()&0xfffffffffffffULL));
            check(std::min(a,b),std::max(a,b),0.0,tau);
            check(std::min(a,b),std::max(a,b),-0.0,tau);
            check(std::min(a,b),std::max(a,b),double(next()%2000000)*1e-6,tau);
        }
        for(double a:{0.0,-0.0,0x1p-1074,0x1p-22,1.0,10.0,181.0})
            for(double b:{0.0,0x1p-1074,0x1p-22,1.0,10.0,181.0})if(a<=b)
                for(double tau:{0x1p-1074,1e-6,0.1,1.0,std::numeric_limits<double>::max()})
                    for(double elapsed:{0.0,-0.0,0x1p-1074,0.1})check(a,b,elapsed,tau);
        std::printf("A09_HOLD_ZERO_EXACT_HOST_PASS checks=%u\n",checks);
    }
#if defined(NEPTUN_A09_EXPONENT_BITS)
    assert(cm::bits(1.4142135623730950488)==0x3ff6a09e667f3bcdULL);
    auto check_mantissa=[](uint64_t u){
        int a=0,b=0;
        double reference=cm::number((u&0x000fffffffffffffULL)|0x3ff0000000000000ULL);
        if(reference>1.4142135623730950488){reference*=0.5;++a;}
        assert(cm::bits(reference)==cm::bits(cm::normalized_mantissa(u,b))&&a==b);
    };
    uint64_t bit_rng=0x583587;
    for(unsigned i=0;i<1048576;++i){
        bit_rng=bit_rng*6364136223846793005ULL+1;
        check_mantissa(bit_rng);
        const double y=cm::number((bit_rng&0x000fffffffffffffULL)|
            ((bit_rng&1)?0x3ff0000000000000ULL:0x3fe0000000000000ULL));
        const int k=int((bit_rng>>40)%2046)-1022;
        assert(cm::bits(cm::scale_normal(y,k))==cm::bits(y*cm::pow2(k)));
    }
    const uint64_t exponent_boundaries[]={0x3fe0000000000000ULL,0x3fefffffffffffffULL,
        0x3ff0000000000000ULL,0x3ff6a09e667f3bccULL,0x3ff6a09e667f3bcdULL,
        0x3ff6a09e667f3bceULL,0x3fffffffffffffffULL};
    for(uint64_t u:exponent_boundaries){
        check_mantissa(u);
        for(int k=-1022;k<=1023;++k)
            assert(cm::bits(cm::scale_normal(cm::number(u),k))==
                   cm::bits(cm::number(u)*cm::pow2(k)));
    }
    std::puts("A09_EXPONENT_BITS_EXACT_HOST_PASS random_pairs=1048576 boundary_scales=14322");
#endif
    double err_log=0,err_exp=0;
    for(int e=-1074;e<=1023;++e){
        const double x=std::ldexp(1.0,e);
        err_log=std::max(err_log,std::abs(cm::log(x)-std::log(x)));
        const double y=cm::exp(std::log(x));
        assert(std::abs(y-x)<=std::max(2e-12*x,std::numeric_limits<double>::denorm_min()));
    }
    for(unsigned k=0;k<=65536;++k){
        const double x=-700.0+1400.0*k/65536;
        err_exp=std::max(err_exp,std::abs(cm::exp(x)/std::exp(x)-1));
        const double a=1.0+k/65536.0;
        err_log=std::max(err_log,std::abs(cm::log(a)-std::log(a)));
        const double t=-0.35+0.7*k/65536;
        if(t)assert(std::abs(cm::expm1(t)/std::expm1(t)-1)<2e-12);
    }
    assert(err_log<2e-12&&err_exp<2e-12);
    assert(std::isnan(cm::log(-1))&&std::isinf(cm::log(0))&&cm::log(0)<0);
    assert(cm::exp(-1000)==0&&std::isinf(cm::exp(1000)));
    assert(std::abs(cm::expm1(-1e-20)/std::expm1(-1e-20)-1)<1e-14);
    std::printf("A08_COMPACT_MATH_PASS log_abs=%.9g exp_rel=%.9g\n",err_log,err_exp);
    unsigned state_checks=0;
    for(auto mode:{channel::Mode::Manual,channel::Mode::Auto,channel::Mode::Guard}){
        auto config=cfg;config.mode=mode;
        channel::State original;target_state::State compact;
        assert(original.configure(config,0,7000000000LL)&&compact.configure(config,0,7000000000LL));
        assert(original.set_running(true)&&compact.set_running(true));
        if(mode==channel::Mode::Guard)assert(original.begin_reference()&&compact.begin_reference());
        for(unsigned k=1;k<=256;++k){
            if(k==65&&mode==channel::Mode::Guard)assert(original.freeze_reference()&&compact.freeze_reference());
            bounded::Block block{};
            IQ8 input[32];
            for(unsigned j=0;j<32;++j)input[j]={int8_t(1+(k+j*7)%96),int8_t((k+j)%31)};
            if(k==120)input[0].i=127;
            assert(bounded::collect<bounded::Path::FloatCorrected>(input,32,block));
            channel::Measurement m{original.ticket(),k,uint64_t(k)*2000,0.002,k%7!=0,true,block};
            assert(original.accept(m)==compact.accept(m));
            const auto a=original.snapshot(m.end_us),b=compact.snapshot(m.end_us);
            auto level=[](Level x,Level y){assert(x.valid==y.valid);if(x.valid)assert(x.db==y.db||std::abs(x.db-y.db)<1e-8);};
            assert(a.quality==b.quality&&a.continuous==b.continuous&&a.background_ready==b.background_ready&&a.guard_frozen==b.guard_frozen);
            level(a.avg,b.avg);level(a.act,b.act);level(a.display_avg,b.display_avg);
            assert(a.avg_bar.valid==b.avg_bar.valid&&a.avg_bar.lit==b.avg_bar.lit&&a.act_bar.valid==b.act_bar.valid&&a.act_bar.lit==b.act_bar.lit);
            assert(a.comparison.valid==b.comparison.valid&&a.comparison.outside==b.comparison.outside);
            if(a.comparison.valid)assert(std::abs(a.comparison.delta_db-b.comparison.delta_db)<1e-8);
            assert(a.level_tone.audible==b.level_tone.audible);
            if(a.level_tone.audible)assert(std::abs(a.level_tone.hz-b.level_tone.hz)<1e-8);
            ++state_checks;
        }
        assert(original.snapshot(9999999).quality==compact.snapshot(9999999).quality);
        const auto old_ticket=compact.ticket();
        assert(compact.configure(compact.settings(),0,7000000000LL)&&compact.running());
        const auto reset_snapshot=compact.snapshot(9999999);
        assert(reset_snapshot.quality==channel::Quality::Waiting&&!reset_snapshot.background_ready&&!reset_snapshot.guard_frozen);
        assert(compact.ticket().epoch!=old_ticket.epoch&&compact.ticket().id==old_ticket.id);
        assert(original.set_running(false)&&compact.set_running(false));
        assert(original.snapshot(0).quality==compact.snapshot(0).quality);
    }
    // Same binary64 state math and exact 68-byte CORE result for the finite
    // acquisition specialization; reference path remains available.
    unsigned finite_checks=0;
    auto compare_projection=[&](const channel::Snapshot& snap,presentation::Identity id,
                                channel::Mode mode,const bt::Stamp& stamp){
        neptun_ipc::IndicatorResult a{},b{};
        const bool ra=bt::project(screen::adapt(snap,id,mode),stamp,a);
        const bool rb=bt::project_snapshot(snap,id,mode,stamp,b);
        assert(ra==rb);
        if(ra){
            uint8_t aa[68],bb[68];
            assert(neptun_ipc::pack_result(aa,a)&&neptun_ipc::pack_result(bb,b));
            for(unsigned j=0;j<68;++j)assert(aa[j]==bb[j]);
        }
        ++finite_checks;
    };
    for(auto mode:{channel::Mode::Manual,channel::Mode::Auto,channel::Mode::Guard}){
        auto config=cfg;config.mode=mode;
        target_state::State general,finite;
        assert(general.configure(config,0,7000000000LL)&&finite.configure(config,0,7000000000LL));
        assert(general.set_running(true)&&finite.set_running(true));
        if(mode==channel::Mode::Guard)assert(general.begin_reference()&&finite.begin_reference());
        for(unsigned k=1;k<=256;++k){
            if(k==65&&mode==channel::Mode::Guard)assert(general.freeze_reference()&&finite.freeze_reference());
            IQ8 input[32];bounded::Block block{};
            for(unsigned j=0;j<32;++j)input[j]={int8_t((k+j*7)%97),int8_t((k+j)%31)};
            if(k%31==0)input[0].i=127;
            if(k%29==0)for(auto& x:input)x={0,0};
            assert(bounded::collect<bounded::Path::FloatCorrected>(input,32,block));
            channel::Measurement m{general.ticket(),k,uint64_t(k)*2000,0.002,false,true,block};
            auto wrong=m;wrong.contiguous=true;
            assert(finite.accept_finite(wrong)==channel::Publish::Rejected);
            assert(general.accept(m)==finite.accept_finite(m));
            const auto a=general.snapshot(m.end_us),b=finite.snapshot(m.end_us);
            const presentation::Identity id{m.ticket.profile_generation,m.ticket.id,m.ticket.epoch,k,m.end_us};
            const bt::Stamp stamp{true,k*2u,m.end_us,1000};
            compare_projection(a,id,mode,stamp);
            compare_projection(b,id,mode,stamp);
            neptun_ipc::IndicatorResult ra{},rb{};
            assert(a.quality==b.quality&&a.continuous==b.continuous&&a.background_ready==b.background_ready&&a.guard_frozen==b.guard_frozen);
            const bool ok=bt::project(screen::adapt(a,id,mode),stamp,ra);
            assert(ok==bt::project_snapshot(b,id,mode,stamp,rb));
            if(ok){
                uint8_t aa[68],bb[68];
                assert(neptun_ipc::pack_result(aa,ra)&&neptun_ipc::pack_result(bb,rb));
                for(unsigned j=0;j<68;++j)assert(aa[j]==bb[j]);
            }
        }
    }
    // Boundary combinations for independent level, count, comparison and tone.
    const double values[]={-std::numeric_limits<double>::infinity(),-4000,-1.25,0,1.25,4000,
                           std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()};
    for(double primary:values)for(double secondary:values)for(unsigned mask=0;mask<64;++mask){
        channel::Snapshot s{};
        s.quality=channel::Quality::Fresh;s.sequence=1;s.end_us=1000;
        s.display_avg={bool(mask&1),primary};s.act={bool(mask&2),secondary};
        s.avg={bool(mask&4),secondary};s.avg_bar={bool(mask&8),unsigned(mask&1?60:61)};
        s.act_bar={bool(mask&16),unsigned(mask&2?60:61)};
        s.comparison={bool(mask&32),false,primary};
        s.level_tone={bool(mask&4),mask&8?65535.0:0.5};
        compare_projection(s,{7,9,1,1,1000},channel::Mode::Auto,{true,1,1000,1000});
    }
    // Exact binary64 Horner oracle: previous F1 expression, not libm alone.
    auto exp_tail_reference=[](double r){return r*(1+r*(1.0/2+r*(1.0/6+r*(1.0/24+r*(1.0/120+r*(1.0/720+r*(1.0/5040+r*(1.0/40320+r*(1.0/362880+r*(1.0/3628800+r*(1.0/39916800+r/479001600)))))))))));};
    auto log_reference=[](double x){
        if(x==0)return -std::numeric_limits<double>::infinity();
        if(x<0)return std::numeric_limits<double>::quiet_NaN();
        if(!std::isfinite(x))return x;
        uint64_t u=cm::bits(x);int e=int((u>>52)&2047)-1023;
        if(e==-1023){u=cm::bits(x*0x1p54);e=int((u>>52)&2047)-1023-54;}
        double m=cm::number((u&0x000fffffffffffffULL)|0x3ff0000000000000ULL);
        if(m>1.4142135623730950488){m*=0.5;++e;}
        const double t=(m-1)/(m+1),z=t*t;
        const double y=2*t*(1+z*(1.0/3+z*(1.0/5+z*(1.0/7+z*(1.0/9+z*(1.0/11+z*(1.0/13+z*(1.0/15+z/17))))))));
        return (e*0.69314718036912381649+y)+e*1.90821492927058770002e-10;
    };
#if defined(NEPTUN_A09_LOG_PAIR)
    // Independent original polynomial, exact bit comparisons, including
    // every exponent whose normalized power stays normal and adjacent
    // sqrt(2) mantissas. No relaxation of the existing wire tests.
    unsigned pair_checks=0;
    uint64_t pair_rng=0x91a2b3c4d5e6f708ULL;
    for(unsigned e=15;e<2047;++e)for(unsigned k=0;k<256;++k){
        pair_rng=pair_rng*6364136223846793005ULL+1;
        const uint64_t m=k==0?0:k==1?1:k==2?0xfffffffffffffULL:
            k==3?0x6a09e667f3bcdULL:k==4?0x6a09e667f3bccULL:
            k==5?0x6a09e667f3bceULL:pair_rng&0xfffffffffffffULL;
        const double v=cm::number((uint64_t(e)<<52)|m);
        Level abs{};double raw=0;
        assert(cm::paired_dbfs(v,abs,raw)&&abs.valid);
        assert(cm::bits(raw)==cm::bits(log_reference(v)*0.43429448190325182765));
        assert(cm::bits(abs.db)==cm::bits(10*(log_reference(v/16384.0)*0.43429448190325182765)));
        pair_checks+=2;
    }
    for(double x:{0.0,-0.0,-1.0,std::numeric_limits<double>::infinity(),
                  std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::min()}){
        Level abs{true,123};double raw=42;
        assert(!cm::paired_dbfs(x,abs,raw)&&abs.valid&&abs.db==123&&raw==42);
    }
    std::printf("A09_LOG_PAIR_EXACT_HOST_PASS checks=%u\n",pair_checks);
#endif
    unsigned exact_checks=0;
#if defined(NEPTUN_A09_UNIFIED_BITS)
    // Independent prior compact expressions. Check every exponent/sign
    // class and adjacent threshold values, with NaN classification (not
    // host-dependent signaling-NaN payload propagation) as the oracle.
    auto exp_reference=[&](double x){
        if((cm::bits(x)<<1)==0)return 1.0;
        if(std::isnan(x))return x;
        if(x>709.782712893384)return std::numeric_limits<double>::infinity();
        if(x< -745.1332191019411)return 0.0;
        const int k=int(x*1.4426950408889634074+(x>=0?0.5:-0.5));
        const double r=(x-k*0.69314718036912381649)-k*1.90821492927058770002e-10;
        const double y=1+exp_tail_reference(r);
        if(k>1023)return (y*2)*cm::pow2(1023);
        if(k< -1022)return (y*cm::pow2(k+54))*0x1p-54;
        return y*cm::pow2(k);
    };
    auto same=[](double a,double b){return std::isnan(a)?std::isnan(b):cm::bits(a)==cm::bits(b);};
    unsigned unified_checks=0;
    auto unified_case=[&](double x){
        assert(same(log_reference(x),cm::log(x)));
        assert(same(exp_reference(x),cm::exp(x)));
        const double e=x>=-0.34657359027997265&&x<=0.34657359027997265?exp_tail_reference(x):exp_reference(x)-1;
        assert(same(e,cm::expm1(x)));
        unified_checks+=3;
    };
    uint64_t unified_rng=0x91a2b3c4d5e6f708ULL;
    for(unsigned exp=0;exp<2048;++exp)for(unsigned sign=0;sign<2;++sign)
        for(unsigned sample=0;sample<32;++sample){
            unified_rng=unified_rng*6364136223846793005ULL+1;
            const uint64_t mantissa=sample==0?0:sample==1?1:sample==2?0xfffffffffffffULL:unified_rng&0xfffffffffffffULL;
            unified_case(cm::number((uint64_t(sign)<<63)|(uint64_t(exp)<<52)|mantissa));
        }
    for(double x:{-745.1332191019411,709.782712893384,-0.34657359027997265,0.34657359027997265,-0.0,0.0}){
        unified_case(x);unified_case(std::nextafter(x,-std::numeric_limits<double>::infinity()));
        unified_case(std::nextafter(x,std::numeric_limits<double>::infinity()));
    }
    std::printf("A09_UNIFIED_EXACT_NUMERIC_HOST_PASS checks=%u\n",unified_checks);
#endif
    for(unsigned k=0;k<=65536;++k){
        const double x=-0.34657359027997265+0.6931471805599453*k/65536;
        assert(cm::bits(cm::exp_tail(x))==cm::bits(exp_tail_reference(x)));
        const double y=1.0+k/65536.0;
        assert(cm::bits(cm::log(y))==cm::bits(log_reference(y)));
        exact_checks+=2;
    }
    for(int e=-1074;e<=1023;++e){
        const double x=std::ldexp(1.0,e);
        assert(cm::bits(cm::log(x))==cm::bits(log_reference(x)));
        ++exact_checks;
    }
    for(unsigned k=0;k<65536;++k){
        const Scale scale{-60.0,0.5+double(k%17)/16,0.5,1u+k%60};
        const Level level{true,-100.0+double(k)/512};
        const auto a=led(level,scale),b=target_state::led_fresh(level,scale);
        assert(a.valid==b.valid&&a.lit==b.lit);++exact_checks;
    }
    for(double x:values)for(unsigned mask=0;mask<8;++mask){
        Scale scale{-50,1,0.5,mask&1?UINT32_MAX:60u};
        if(mask&2)scale.step=0;
        const Level level{bool(mask&4),x};
        const auto a=led(level,scale),b=target_state::led_fresh(level,scale);
        assert(a.valid==b.valid&&a.lit==b.lit);++exact_checks;
    }
    constexpr uint64_t boundary=(UINT64_MAX/1000000u)*1000u-1u;
    const uint64_t ticks_cases[]={0,1,999,1000,1001,UINT32_MAX,UINT64_C(0x100000000),
        boundary-1,boundary,boundary+1,UINT64_MAX};
    for(auto ticks:ticks_cases){
        const auto got=bt::stamp_milliseconds(ticks);
        const auto seconds=ticks/1000;
        const bool valid=seconds<=UINT64_MAX/1000000u-1;
        assert(got.qualified==valid);
        if(valid)assert(got.end_ticks==ticks&&got.ticks_per_second==1000&&
            got.end_us==seconds*1000000u+(ticks%1000)*1000000u/1000);
        ++exact_checks;
    }
    // Full producer/client transactions exercise the actual native branch
    // (including ACT peak correction, no-data, DMA error and retirement semantics).
    unsigned shared_envelope_checks=0;
    // Compare the original double expression with the integer-scaled
    // denominator used by State on every supported moment count.
    for(uint32_t count=1;count<=131071;++count){
        const uint32_t sum=count*(1u+(count%2896u));
        const double legacy_mean=double(sum)/(16.0*count);
        const double shared_mean=double(sum)/double(count*16u);
        assert(cm::bits(legacy_mean)==cm::bits(shared_mean));
        ++shared_envelope_checks;
    }
    std::printf("A09_SHARED_ENVELOPE_HOST_PASS checks=%u\n",shared_envelope_checks);
    unsigned transaction_checks=0;
    for(auto mode:{channel::Mode::Manual,channel::Mode::Auto,channel::Mode::Guard}){
        uint8_t legacy_bytes[512]{},native_bytes[512]{};
        neptun_ipc::SharedWindow lw(legacy_bytes,sizeof legacy_bytes),nw(native_bytes,sizeof native_bytes);
        neptun_ipc::IndicatorClient lc(lw),nc(nw);
        neptun_ipc::IndicatorProducer lp(lw),np(nw);
        auto settings=cfg;settings.mode=mode;
        target_state::State ls,ns;
        assert(ls.configure(settings,0,7000000000LL)&&ns.configure(settings,0,7000000000LL));
        assert(ls.set_running(true)&&ns.set_running(true));
        assert(!ns.fresh_snapshot(0));
        if(mode==channel::Mode::Guard)assert(ls.begin_reference()&&ns.begin_reference());
        assert(lc.open(3)&&nc.open(3)&&lp.open(3)&&np.open(3));
        uint64_t lseq=0,nseq=0;
        bt::PulseMemory lpeak,npeak;
        for(unsigned k=1;k<=256;++k){
            if(k==65&&mode==channel::Mode::Guard)assert(ls.freeze_reference()&&ns.freeze_reference());
            auto acquire_block=[&](bounded::Block& b){
                if(k%19==0)return bt::Capture::DmaError;
                if(k%17==0)return bt::Capture::NoData;
                IQ8 input[32]{};
                for(unsigned j=0;j<32;++j)input[j]={int8_t((k+j*7)%97),int8_t((k+j)%31)};
                if(k%31==0)input[0].i=127;
                if(k%29==0)for(auto& x:input)x={0,0};
                return bounded::collect<bounded::Path::FloatCorrected>(input,32,b)?bt::Capture::Complete:bt::Capture::Fault;
            };
            auto clock_tick=[&](){return bt::Stamp{true,k*2u,uint64_t(k)*2000,1000};};
            assert(lc.submit(request)&&nc.submit(request));
            assert(bt::serve(lp,ls,lseq,{true,true,20000000,&lpeak},acquire_block,clock_tick));
            neptun_ipc::IndicatorRequest accepted_request{};
            assert(np.accept(accepted_request));
            assert(bt::serve_accepted<true>(np,accepted_request,ns,nseq,{true,true,20000000,&npeak},acquire_block,clock_tick));
            neptun_ipc::IndicatorResult lr{},nr{};
            auto lst=neptun_ipc::Status::Fault,nst=lst;
            assert(lc.collect(true,lr,lst)&&nc.collect(true,nr,nst));
            assert(lst==nst&&lseq==nseq&&lpeak.valid==npeak.valid&&cm::bits(lpeak.held)==cm::bits(npeak.held));
            assert(!std::memcmp(legacy_bytes,native_bytes,sizeof legacy_bytes));
            // A retired transaction cannot be served a second time.
            assert(!bt::serve_accepted<true>(np,accepted_request,ns,nseq,{true,true,20000000,&npeak},acquire_block,clock_tick));
            assert(!std::memcmp(legacy_bytes,native_bytes,sizeof legacy_bytes));
            const uint64_t now=uint64_t(k)*2000;
            assert(bool(ns.fresh_snapshot(now))==(ns.snapshot(now).quality==channel::Quality::Fresh));
            assert(!ns.fresh_snapshot(now+settings.max_age_us+1));
            if(lst==neptun_ipc::Status::Complete){
                bounded::Block check{};
                assert(acquire_block(check)==bt::Capture::Complete);
                assert(cm::bits(ns.accepted_envelope())==cm::bits(double(check.sum_q4)/(16.0*check.count)));
                uint8_t aa[68],bb[68];
                assert(neptun_ipc::pack_result(aa,lr)&&neptun_ipc::pack_result(bb,nr));
                assert(!std::memcmp(aa,bb,sizeof aa));
            }
            ++transaction_checks;
        }
        assert(ls.set_running(false)&&ns.set_running(false)&&!ns.fresh_snapshot(512000));
    }
    // Independently compare the linear-domain shortcut against the old
    // logarithmic selection, including near-equal inputs and zero power.
    unsigned pulse_checks=0,pulse_skips=0;
    auto pulse_case=[&](double a,double p){
        const auto current=cm::dbfs(a*a);
        const auto candidate=cm::dbfs(p*p);
        const bool raises=candidate.valid&&(!current.valid||candidate.db>current.db);
        const bool check=bt::pulse_may_raise(current,a,p);
        if(!check){assert(!raises);++pulse_skips;}
#if defined(NEPTUN_A09_PREPARED)
        const auto expected=check&&raises?candidate:current;
        const auto prepared=bt::prepared_activity(a,p);
        assert(prepared.valid==expected.valid&&cm::bits(prepared.db)==cm::bits(expected.db));
#endif
        // For the normal bounded domain the new bit gate must match
        // the previous floating gate, not just reject safely.
        if(a>=std::numeric_limits<double>::min()*2&&a<=182.0&&p>=0&&p<=182.0)
            assert(check==(p!=0&&p!=a&&p>a*0.5));
        ++pulse_checks;
    };
    for(unsigned k=0;k<=32768;++k){
        const double a=std::sqrt(double(k));
        for(double p:{0.0,a,a*0.125,a*0.5,std::nextafter(a*0.5,0.0),
                      std::nextafter(a*0.5,182.0),std::nextafter(a,0.0),
                      std::nextafter(a,182.0),std::min(182.0,a*2),
                      std::min(182.0,std::nextafter(a*2,182.0)),std::min(182.0,a*4)})pulse_case(a,p);
    }
    uint64_t pulse_rng=0x9e3779b97f4a7c15ULL;
    for(unsigned k=0;k<65536;++k){
        pulse_rng^=pulse_rng<<13;pulse_rng^=pulse_rng>>7;pulse_rng^=pulse_rng<<17;
        const double a=double(uint32_t(pulse_rng))/4294967295.0*182.0;
        const double p=double(uint32_t(pulse_rng>>32))/4294967295.0*182.0;
        pulse_case(a,p);
    }
    for(int e=-1074;e<=0;++e){
        const double a=std::ldexp(1.0,e);
        pulse_case(a,a);pulse_case(a,a*0.5);pulse_case(a,0.0);
    }
    assert(bt::pulse_may_raise(Level{},1.0,0.0));
    assert(bt::pulse_may_raise(cm::dbfs(1),1.0,std::numeric_limits<double>::quiet_NaN()));
    assert(pulse_skips>0);
    std::printf("A09_SHARED_ACT_LOG_GATE_HOST_PASS checks=%u skipped=%u\n",pulse_checks,pulse_skips);
    // Same wire and LED results for a candidate native AVG conversion.
    // Include the finite integer-moment domain and arbitrary valid scales.
    unsigned avg_cases=0,avg_fast=0;
    auto avg_case=[&](double power,const Scale& scale){
        const auto exact=cm::dbfs(power);
        for(bool with_scale:{false,true}){
            Level got{};Bar bar{};
            if(target_state::finite_avg_fp32(power,with_scale?&scale:nullptr,got,bar)){
                assert(bt::decimal_db_native(got.valid,got.db)==bt::decimal_db_native(exact.valid,exact.db));
                assert(std::abs(got.db-exact.db)<0.0003);
                if(with_scale){
                    const auto expected=target_state::led_configured(exact,scale);
                    assert(expected.valid==bar.valid&&expected.lit==bar.lit);
                }
                ++avg_fast;
            }
            ++avg_cases;
        }
    };
    for(unsigned k=0;k<=32768;++k){
        const Scale s{-120.0+double(k%50),0.01+double(k%97)/20,0.5,60};
        avg_case(double(k),s);
        avg_case(double(k)/131071.0,s);
        if(k)avg_case(double(k)/2048.0,s);
    }
    for(int k=-940;k<=31;++k){
        const double p=full_scale_power*std::pow(10.0,(double(k)+0.5)/100.0);
        for(double x:{std::nextafter(p,0.0),p,std::nextafter(p,32768.0)}){
            const auto l=cm::dbfs(x);
            const Scale s{l.db-0.5,1,0.5,60};
            avg_case(x,s);
        }
    }
    assert(avg_fast>0&&avg_fast<avg_cases);
    std::printf("A09_NATIVE_AVG_FP32_HOST_PASS cases=%u fast=%u\n",avg_cases,avg_fast);
    unsigned shared_policy_checks=0;
    for(unsigned k=0;k<=65536;++k){
        const double held=double(k%1024)/8;
        const double target=double((k*7)%1024)/8;
        const double elapsed=double(k%8192)/8192;
        const double release=0.001+double(k%31)/8;
        const double expected=target+(held-target)*cm::exp(-elapsed/release);
        assert(cm::bits(expected)==cm::bits(cm::decay_toward(target,held,elapsed,release)));
        const policy::Response r{release,release*2};
        const double smooth=held+(target-held)*(-cm::expm1(-elapsed/(target>held?r.rise:r.fall)));
        assert(cm::bits(smooth)==cm::bits(target_policy::smooth(held,target,elapsed,r)));
        shared_policy_checks+=2;
    }
    // All half-integer boundaries of the bounded quantizer, including
    // the immediately adjacent representable binary64 values.
    unsigned quantizer_checks=0;
    for(unsigned k=0;k<65536;++k){
        const double h=double(k)+0.5;
        for(double x:{std::nextafter(h,0.0),h,std::nextafter(h,65536.0)}){
            assert(bt::round_small(x)==int32_t(std::round(x)));
            assert(bt::round_small(-x)==int32_t(std::round(-x)));
            quantizer_checks+=2;
        }
    }
    for(int k=presentation::finite_min-1;k<=presentation::finite_max+1;++k){
        const double h=(double(k)+0.5)/10;
        for(double x:{std::nextafter(h,-std::numeric_limits<double>::infinity()),h,
                      std::nextafter(h,std::numeric_limits<double>::infinity())}){
            assert(bt::decimal_db_native(true,x)==presentation::decimal_db(true,x));
            assert(bt::decimal_db_native(false,x)==presentation::decimal_db(false,x));
            quantizer_checks+=2;
        }
    }
    for(double x:values){
        assert(bt::decimal_db_native(true,x)==presentation::decimal_db(true,x));
        ++quantizer_checks;
    }
    for(uint32_t n=1;n<=bounded::max_count;++n){
        assert(cm::bits(double(n*16u))==cm::bits(16.0*double(n)));
        ++quantizer_checks;
    }
    for(double x:{-65536.0,-0.0,0.0,65536.0,std::numeric_limits<double>::denorm_min()}){
        assert(bt::round_small(x)==int32_t(std::round(x)));++quantizer_checks;
    }
    unsigned sqrt_checks=0;
    auto sqrt_case=[&](uint64_t x){
        assert(cm::bits(cm::sqrt_uint(x))==cm::bits(std::sqrt(double(x))));
        assert(cm::bits(cm::sqrt_uint_restoring(x))==cm::bits(std::sqrt(double(x))));
        ++sqrt_checks;
    };
#if defined(NEPTUN_A09_COMPACT_SQRT)
    // Full-width random values and all truncated integer bit widths.
    // Independent correctly rounded binary64 sqrt oracle, unchanged.
    uint64_t compact_rng=0x603593;
    for(unsigned i=0;i<1048576;++i){
        compact_rng=compact_rng*6364136223846793005ULL+1;
        sqrt_case(compact_rng);
        sqrt_case(compact_rng>>(i%64));
    }
    std::puts("A09_COMPACT_SQRT_RANDOM_HOST_PASS cases=2097152");
#endif
    // Exhaustive ADC domain and small integer moments.
    for(uint64_t x=0;x<=131071;++x)sqrt_case(x);
    for(unsigned e=0;e<64;++e){
        const uint64_t base=uint64_t(1)<<e;
        for(unsigned k=0;k<=64;++k){
            if(base>=k)sqrt_case(base-k);
            if(base<=UINT64_MAX-k)sqrt_case(base+k);
            sqrt_case(UINT64_MAX-k);
        }
    }
    // Seed exponent transition, representable integer conversion edges
    // and values immediately around perfect squares near that transition.
    for(unsigned e=1;e<32;++e){
        const uint64_t q=uint64_t(1)<<e;
        for(unsigned k=0;k<=64;++k){
            const uint64_t lo=q-k*(k<=q);
            const uint64_t hi=q+k;
            const uint64_t a=lo*lo,b=hi*hi;
            sqrt_case(a);sqrt_case(b);
            if(a)sqrt_case(a-1);
            sqrt_case(a+1);sqrt_case(b-1);sqrt_case(b+1);
        }
    }
    uint64_t rng=0xd1b54a32d192ed03ULL;
    for(unsigned k=0;k<65536;++k){
        rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;
        sqrt_case(rng);
        const uint64_t q=uint32_t(rng),square=q*q;
        sqrt_case(square);
        if(square)sqrt_case(square-1);
        if(square<UINT64_MAX)sqrt_case(square+1);
    }
    unsigned policy_checks=0;
    const double inf=std::numeric_limits<double>::infinity();
    const double endpoints[]={-inf,-1.0,-0.0,0.0,std::numeric_limits<double>::denorm_min(),
        1.0,std::nextafter(182.0,0.0),182.0,std::nextafter(182.0,inf),
        std::nextafter(32768.0,0.0),32768.0,std::nextafter(32768.0,inf),
        std::numeric_limits<double>::max(),inf,std::numeric_limits<double>::quiet_NaN()};
    assert(cm::bits(32768.0)==0x40e0000000000000ULL);
    assert(cm::bits(182.0)==0x4066c00000000000ULL);
    for(double sec:endpoints)for(double pow:endpoints)for(double act:endpoints)for(unsigned mask=0;mask<4;++mask){
        policy::Observation o{uint64_t(mask&1),sec,pow,act,bool(mask&2),false,true,false};
        assert(target_policy::usable(o)==policy::usable(o));
        ++policy_checks;
    }
    for(unsigned k=0;k<65536;++k){
        rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;
        const double x=cm::number(rng);
        policy::Observation o{1,1.0,0.0,0.0,true,false,true,false};
        o.power=x;assert(target_policy::usable(o)==policy::usable(o));++policy_checks;
        o.power=0;o.activity=x;assert(target_policy::usable(o)==policy::usable(o));++policy_checks;
        o.activity=0;o.seconds=x;assert(target_policy::usable(o)==policy::usable(o));++policy_checks;
    }
    unsigned f8_checks=0;
    for(double x:endpoints)for(double y:endpoints){
        const policy::Response r{x,y};
        const policy::PeakConfig p{x,y};
        const policy::CompareConfig c{x,y};
        assert(target_policy::valid(r)==policy::valid(r));
        assert(target_policy::valid(p)==policy::valid(p));
        assert(target_policy::valid(c)==policy::valid(c));
        f8_checks+=3;
        for(unsigned field=0;field<6;++field){
            ToneConfig cfg{-60,0,300,2500,-70};
            Level l{true,-20};
            if(field==0)l.db=x;
            if(field==1)cfg.low=x;
            if(field==2)cfg.high=x;
            if(field==3)cfg.min_hz=x;
            if(field==4)cfg.max_hz=x;
            if(field==5)cfg.squelch=x;
            // Independent reference uses the original libm implementation.
            const auto a=neptun_indicator::tone(l,cfg),b=cm::tone(l,cfg);
            assert(a.audible==b.audible);
            // Finite results: relative tolerance as used for compact math.
            if(a.audible&&std::isfinite(a.hz)&&std::isfinite(b.hz))
                assert(std::abs(a.hz-b.hz)<=std::max(1e-8,std::abs(a.hz)*2e-12));
            ++f8_checks;
        }
    }
    // A configured State is the only caller of the trusted hot path.
    // Exercise validated settings across the full legal scale/tone domain
    // and boundary levels, retaining the checked helpers as oracles.
    // Compare independent public checked paths to the common native
    // observation gate, including failed learning and generation changes.
    unsigned observation_checks=0;
    for(unsigned k=0;k<4096;++k){
        target_policy::AutoBackground a,b;
        target_policy::FrozenReference c,d;
        target_policy::DisplayPeak e,f;
        const policy::Response response{0.01+double(k%17)/10,0.02+double(k%31)/10};
        const policy::CompareConfig comparison{1.0+double(k%20),0.5};
        const policy::PeakConfig peak{double(k%5),0.1};
        for(unsigned i=0;i<24;++i){
            const policy::Observation o{uint64_t(i==15?2:1),i==3?0.0:0.001,
                i==4?32769.0:double((k+i)%32768),i==5?183.0:double(k%182),
                i!=6,false,i!=7,i==8};
            const bool usable=target_policy::usable(o)&&!o.rail_hit;
            if(i==12)assert(c.freeze()==d.freeze());
            const bool checked_update=a.update(o,response);
            const bool native_update=b.update_configured(o,response,usable);
            if(checked_update!=native_update||cm::bits(a.power())!=cm::bits(b.power())){
                std::fprintf(stderr,"shared observation AUTO mismatch k=%u i=%u usable=%d checked=%d:%a native=%d:%a\n",
                    k,i,int(usable),int(checked_update),a.power(),int(native_update),b.power());
                return 1;
            }
            assert(c.learn(o)==d.learn_configured(o,usable));
            assert(cm::bits(c.power())==cm::bits(d.power())&&c.frozen()==d.frozen());
            const auto x=c.compare(o,comparison),y=d.compare_configured(o,comparison,usable);
            assert(x.valid==y.valid&&x.outside==y.outside&&cm::bits(x.delta_db)==cm::bits(y.delta_db));
            assert(e.update_finite_configured(o,peak)==f.update_finite_prechecked(o,peak,usable));
            const auto u=e.value(),v=f.value();
            assert(u.valid==v.valid&&cm::bits(u.value)==cm::bits(v.value)&&cm::bits(u.remaining)==cm::bits(v.remaining));
            ++observation_checks;
        }
    }
    std::printf("A09_SHARED_OBSERVATION_GATE_HOST_PASS cases=%u\n",observation_checks);
    unsigned configured_checks=0;
    for(unsigned k=0;k<4096;++k){
        auto s=cfg;
        s.avg_scale.low=-120.0+double(k%100);
        s.avg_scale.step=0.01+double(k%121)/100;
        s.tone_scale.low=-120.0+double(k%70);
        s.tone_scale.high=s.tone_scale.low+1+double(k%80);
        s.tone_scale.min_hz=20+double(k%800);
        s.tone_scale.max_hz=s.tone_scale.min_hz+double(k%1600);
        s.tone_scale.squelch=-120.0+double(k%100);
        assert(settings_validation::compact(s,0,7000000000LL));
        const auto endpoints=cm::tone_endpoints(s.tone_scale);
        for(double x:{-inf,-121.0,-60.0,-0.0,0.0,1.0,inf,
                      s.tone_scale.squelch,s.tone_scale.low,s.tone_scale.high,
                      std::numeric_limits<double>::quiet_NaN()}){
            for(bool valid:{false,true}){
                const Level l{valid,x};
                const auto a=target_state::led_fresh(l,s.avg_scale);
                const auto b=target_state::led_configured(l,s.avg_scale);
                assert(a.valid==b.valid&&a.lit==b.lit);
                const auto c=cm::tone(l,s.tone_scale);
                const auto d=cm::tone_configured(l,s.tone_scale,endpoints);
#if defined(NEPTUN_A09_PREPARED)
                // Independent original compact interpolation expression.
                Tone exact{};
                const auto& tc=s.tone_scale;
                if(l.valid&&settings_validation::finite(l.db)&&l.db>=tc.squelch){
                    const double x=std::clamp<double>((l.db-tc.low)/(tc.high-tc.low),0.0,1.0);
                    exact={true,cm::exp((1-x)*cm::log(tc.min_hz)+x*cm::log(tc.max_hz))};
                }
                assert(exact.audible==d.audible&&cm::bits(exact.hz)==cm::bits(d.hz));
#endif
                if(c.audible!=d.audible||cm::bits(c.hz)!=cm::bits(d.hz)){
                    std::fprintf(stderr,"configured tone mismatch k=%u valid=%d level=%a checked=%a cached=%a\n",k,int(valid),x,c.hz,d.hz);
                    return 1;
                }
                // Independent original libm path remains an oracle.
                const auto original=neptun_indicator::tone(l,s.tone_scale);
                assert(original.audible==d.audible);
                if(original.audible&&std::isfinite(original.hz)&&std::isfinite(d.hz))
                    assert(std::abs(original.hz-d.hz)<=std::max(1e-8,std::abs(original.hz)*2e-12));
                configured_checks+=3;
            }
        }
        target_policy::DisplayPeak checked,configured;
        for(unsigned i=0;i<8;++i){
            const policy::Observation o{uint64_t(k+1),0.001,10.0,double(k%182),i!=3,false,true,i==5};
            assert(checked.update(o,s.peak)==configured.update_finite_configured(o,s.peak));
            const auto a=checked.value(),b=configured.value();
            assert(a.valid==b.valid&&cm::bits(a.value)==cm::bits(b.value)&&cm::bits(a.remaining)==cm::bits(b.remaining));
            ++configured_checks;
        }
    }
    std::printf("A09_CONFIGURED_MATH_HOST_PASS checks=%u\n",configured_checks);
    // Original F8 dBFS math, including signed zero and invalid input.
    unsigned dbfs_checks=0;
    auto dbfs_case=[&](double x){
        const Level a=(!std::isfinite(x)||x<0)?Level{}:
            Level{true,x==0?-std::numeric_limits<double>::infinity():10*cm::log10(x/full_scale_power)};
        const auto b=cm::dbfs(x);
        assert(a.valid==b.valid&&cm::bits(a.db)==cm::bits(b.db));
        ++dbfs_checks;
    };
    for(double x:endpoints)dbfs_case(x);
    for(unsigned k=0;k<65536;++k){
        rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;
        dbfs_case(cm::number(rng));
    }
    std::printf("A08_M4_F9_RESTORING_SQRT_REFERENCE_PASS checks=%u\n",sqrt_checks);
    std::printf("A08_M4_F9_DBFS_REFERENCE_PASS checks=%u\n",dbfs_checks);
    std::printf("A08_M4_F8_SHARED_VALIDATION_REFERENCE_PASS checks=%u\n",f8_checks);
    std::printf("A08_M4_F7_POLICY_REFERENCE_PASS checks=%u\n",policy_checks);
    std::printf("A08_M4_F6_BOUNDED_SQRT_REFERENCE_PASS checks=%u\n",sqrt_checks);
    std::printf("A08_M4_F5_INTEGER_QUANTIZER_REFERENCE_PASS checks=%u\n",quantizer_checks);
    std::printf("A08_M4_F4_SHARED_POLICY_REFERENCE_PASS checks=%u\n",shared_policy_checks);
    std::printf("A08_M4_F3_NATIVE_TRANSACTION_REFERENCE_PASS checks=%u\n",transaction_checks);
    std::printf("A08_M4_F2_EXACT_REFERENCE_PASS checks=%u\n",exact_checks);
    std::printf("A08_FINITE_DIRECT_WIRE_REFERENCE_PASS checks=%u\n",finite_checks);
    std::printf("A08_TARGET_STATE_REFERENCE_PASS checks=%u\n",state_checks);
    std::puts("A08_BENCH_TRANSACTION_HOST_PASS");
}
