// SPDX-License-Identifier: GPL-2.0-or-later
#include "native_fp32.hpp"
#include "rf_diag.hpp"
#include "scale_calibration.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <random>
using namespace neptun_indicator;
namespace f=native_fp32;
namespace bt=bench_transaction;
namespace w=neptun_ipc;
int main(){
    // Keep the original FP64 validator and exact reference independent.
    // Compare the production setup predicate over both ordinary settings
    // and arbitrary binary64 fields, including overflow midpoint neighbors.
    namespace sv=settings_validation;
    std::mt19937_64 rng(0x734);
    auto number=[](uint64_t u){double x;std::memcpy(&x,&u,8);return x;};
    uint64_t spans=0,configs=0;
    auto check_span=[&](double a,double b){
        if(!std::isfinite(a)||!std::isfinite(b)||!(a<b))return;
        volatile double x=a,y=b;
        assert(sv::finite_tone_span(a,b)==std::isfinite(y-x));++spans;
    };
    for(unsigned i=0;i<2000000;++i){
        check_span(number(rng()),number(rng()));
        uint64_t a=0x7fe0000000000000ULL|(rng()&0xfffffffffffffULL);
        uint64_t b=0x7c90000000000000ULL+(rng()%(0x7ff0000000000000ULL-0x7c90000000000000ULL));
        check_span(-number(a),number(b));check_span(-number(b),number(a));
    }
    for(unsigned i=0;i<100000;++i){
        uint64_t a=0x7fe0000000000000ULL|(rng()&0xfffffffffffffULL);
        uint64_t gap=0x003fffffffffffffULL-2*(0x0010000000000000ULL|(a&0x000fffffffffffffULL));
        double b=std::ldexp(double(gap),970);
        check_span(-number(a),b);check_span(-number(a),std::nextafter(b,0.));
        check_span(-number(a),std::nextafter(b,std::numeric_limits<double>::infinity()));
    }
    channel::Settings seed{};
    seed.profile_generation=7;seed.id=9;seed.max_age_us=1000000;seed.range={99900000,100100000};
    auto check_config=[&](const channel::Settings& s){
        f::Config32 c{};
        const bool ref=channel::valid(s,0,7000000000LL);
        const bool candidate=sv::native_compact(s,0,7000000000LL);
        assert(!candidate||ref);
        if(ref&&c.prepare(s))assert(candidate);
        ++configs;
    };
    check_config(seed);
    for(unsigned i=0;i<200000;++i){
        auto s=seed;s.audio=(i&1)!=0;
        const auto offset=sv::field_offsets[i%(sizeof sv::field_offsets)];
        const uint64_t u=rng();
        std::memcpy(reinterpret_cast<uint8_t*>(&s)+offset,&u,8);
        check_config(s);
    }
    for(unsigned i=0;i<100000;++i){
        auto s=seed;s.audio=(i&1)!=0;
        s.avg_scale.low=-120.0+double(i%121);
        s.avg_scale.step=(1.0+double(i%123))/60;
        s.act_scale=s.avg_scale;
        check_config(s);
    }
    std::printf("A09_NATIVE_SETUP_INTEGER_PROOF_PASS spans=%llu configs=%llu\n",
        (unsigned long long)spans,(unsigned long long)configs);
    // Verify the same prepared config reset contract, including fresh
    // epoch, retained running state, and exact rejected unconfigured path.
    {
        f::State before,after;
        assert(!after.reset_measurement());
        assert(before.configure(seed,0,7000000000LL)&&before.set_running(true));
        assert(after.configure(seed,0,7000000000LL)&&after.set_running(true));
        for(unsigned i=0;i<4096;++i){
            const auto prev=after.ticket();
            assert(before.configure(before.settings(),0,7000000000LL));
            assert(after.reset_measurement());
            const auto a=before.ticket(),b=after.ticket();
            assert(a.epoch==b.epoch&&a.id==b.id&&a.profile_generation==b.profile_generation&&b.epoch==prev.epoch+1);
        }
        // Independent wire checks on the common projection, including
        // zero-power sentinel and half-step neighbors on narrow scales.
        f::Scale32 scale;assert(scale.prepare(seed.avg_scale));
        for(int k=-14000;k<=1000;++k){
            const float db=float(k)*0.01f;
            int16_t q=0;uint32_t count=0;
            const auto expected=f::db10(db);
            for(unsigned bit=0;bit<2;++bit){
                const auto mask=f::project_bar(db,scale,q,count,bit);
                assert(mask==(17u<<bit)&&q==expected&&count==scale.count(db));
            }
        }
        int16_t q=1;uint32_t count=1;
        assert(f::project_bar(-std::numeric_limits<float>::infinity(),scale,q,count,0)==0&&q==0&&count==0);
        std::puts("A09_NATIVE_SHARED_PROJECTION_RESET_PASS");
    }
    {
        namespace cal=scale_calibration;
        cal::ZeroChannel zero[6];
        for(auto& z:zero)z.reset();
        for(unsigned visit=0;visit<4;++visit){
            for(unsigned j=0;j<6;++j){
                presentation::Row row{};
                assert(!zero[j].observe(row,true)&&zero[j].sweeps==visit);
                row.flags=presentation::Fresh;
                row.primary=int16_t(-670+int(j)*10);
                row.secondary=int16_t(-560+int(j)*5);
                assert(zero[j].observe(row,false)&&zero[j].sweeps==visit);
                row.primary-=10;row.secondary-=5;
                assert(zero[j].observe(row,true));
                assert(zero[j].ready()==(visit==3));
            }
        }
        for(unsigned j=0;j<6;++j){
            channel::Settings cfg{};
            assert(zero[j].avg==-670+int(j)*10&&zero[j].act==-560+int(j)*5);
            const int16_t floor[]={zero[j].avg,zero[j].act};
            Scale* scales[]={&cfg.avg_scale,&cfg.act_scale};
            for(unsigned i=0;i<2;++i){
                auto& s=*scales[i];const auto hi=cal::high(s);
                assert(cal::zero_two(s,floor[i]));
                f::Scale32 exact{};
                assert(exact.prepare(s)&&exact.count(float(floor[i])*0.1f)==2);
                assert(std::abs(cal::high(s)-hi)<1e-9);
                const double saved=s.low;
                assert(!cal::zero_two(s,presentation::unavailable)&&s.low==saved);
                assert(!cal::zero_two(s,300)&&s.low==saved);
            }
        }
        for(auto& z:zero){
            z.reset();
            presentation::Row row{};
            assert(!z.observe(row,false)&&!z.seen&&!z.ready());
            row.flags=presentation::Fresh;row.primary=-790;row.secondary=-720;
            assert(z.observe(row,false)&&z.avg==-790&&z.act==-720&&z.sweeps==0);
            row.primary=-800;row.secondary=-700;
            assert(z.observe(row,true)&&z.avg==-790&&z.act==-700&&z.sweeps==1);
        }
        cal::ZeroRun<6> run;
        using Run=decltype(run);
        presentation::Row row{};
        row.flags=presentation::Fresh;row.primary=-610;row.secondary=-590;
        run.start();
        assert(run.capture(0,row,false,false)&&run.stop()==Run::Collect&&!run.active());
        run.start();
        assert(!run.capture(0,row,false,true)&&run.stop()==Run::Retry);
        run.start();
        assert(!run.capture(0,presentation::Row{},false,false)&&run.stop()==Run::Retry);
        run.start();
        for(unsigned i=0;i<4;++i)for(unsigned j=0;j<6;++j){
            assert(run.capture(j,row,false,false));
            assert(run.capture(j,row,true,false)==(i!=3||j!=5));
        }
        assert(run.stop()==Run::Ready&&run.stop()==Run::Idle);
        std::puts("SIX_CHANNEL_TERMINATED_ZERO_PASS");
    }
    unsigned checks=0;
    for(auto mode:{channel::Mode::Manual,channel::Mode::Auto,channel::Mode::Guard}){
        channel::Settings cfg{};
        cfg.profile_generation=7;cfg.id=9;cfg.range={99900000,100100000};cfg.max_age_us=1000000;
        cfg.mode=mode;cfg.audio=true;cfg.tone_scale.squelch=-150;
        target_state::NativeState exact;
        f::State fast;
        auto oracle_cfg=cfg;oracle_cfg.mode=channel::Mode::Manual;
        assert(exact.configure(oracle_cfg,0,7000000000LL)&&exact.set_running(true));
        assert(fast.configure(cfg,0,7000000000LL)&&fast.set_running(true));
        uint8_t a[512]{},b[512]{};
        w::SharedWindow wa(a,512),wb(b,512);
        w::IndicatorClient ca(wa),cb(wb);w::IndicatorProducer pa(wa),pb(wb);
        assert(ca.open(7)&&cb.open(7)&&pa.open(7)&&pb.open(7));
        uint64_t sa=0,sb=0;
        bt::PulseMemory old_pulse;f::Pulse new_pulse;
        visit_average::Average oa,na;
        for(unsigned k=1;k<=4096;++k){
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
            f::Context y{true,20000000,&new_pulse,nullptr,20000000};
            x.average=&oa;x.average_depth=4;y.average=&na;y.average_depth=4;
            assert((bt::serve_accepted<true,fractional_moments::Block,true>(pa,ra,exact,sa,x,acquire,stamp)));
            assert(f::serve_accepted(pb,rb,fast,sb,y,acquire,stamp));
            w::Status as=w::Status::Fault,bs=as;w::IndicatorResult ar{},br{};
            assert(ca.collect(true,ar,as)&&cb.collect(true,br,bs)&&as==bs&&sa==sb);
            if(as==w::Status::Complete){
                assert(ar.profile==br.profile&&ar.channel==br.channel&&ar.sequence==br.sequence&&
                       ar.end_ticks==br.end_ticks);
                assert((ar.valid_mask&38u)==(br.valid_mask&38u));
                assert(!(br.valid_mask&8u));
                if(ar.valid_mask&2u)assert(std::abs(int(ar.secondary_db10)-br.secondary_db10)<=1);
                if(ar.valid_mask&4u)assert(std::abs(int(ar.absolute_db10)-br.absolute_db10)<=1);
                if(ar.valid_mask&32u)assert(std::abs(int(ar.secondary_count)-int(br.secondary_count))<=1);
                assert(br.unit==1&&(ar.valid_mask&23u)==(br.valid_mask&23u));
                if(ar.valid_mask&1u)assert(std::abs(int(ar.primary_db10)-br.primary_db10)<=1);
                if(ar.valid_mask&16u)assert(std::abs(int(ar.primary_count)-int(br.primary_count))<=1);
                if(mode==channel::Mode::Guard)assert(!(br.valid_mask&64u));
                else{
                    assert(ar.valid_mask==br.valid_mask);
                    if(ar.valid_mask&64u)assert(std::abs(int(ar.tone_hz)-br.tone_hz)<=2);
                }
            }
            ++checks;
        }
        assert(ca.close(true)&&cb.close(true)&&pa.close(true)&&pb.close(true));
    }
    // Sound modes use identical accepted measurements, and the original
    // SND pitch remains the independent reference. Invalid/zero activity
    // never creates an ACT tone. MIX falls back exactly to SND.
    {
        auto cfg=seed;cfg.audio=true;cfg.mode=channel::Mode::Manual;
        cfg.tone_scale.low=-100;cfg.tone_scale.high=-20;
        cfg.tone_scale.min_hz=100;cfg.tone_scale.max_hz=4000;
        cfg.tone_scale.squelch=-90;
        f::Config32 c{};assert(c.prepare(cfg));
        auto ref=c;ref.squelch=-1000;
        unsigned cases=0;
        for(int db=-150;db<=0;++db){
            uint16_t previous=0;
            for(unsigned a=0;a<=61;++a){
                for(bool valid:{false,true}){
                    const float level=float(db);
                    const float act_db=valid?c.act.low+float(a)/(c.act.inverse*4.0f):
                        std::numeric_limits<float>::quiet_NaN();
                    assert(c.sound_tone(level,act_db,0)==c.tone(level));
                    const auto act=c.sound_tone(level,act_db,1);
                    const auto mix=c.sound_tone(level,act_db,2);
                    if(level<c.squelch)assert(!act&&!mix);
                    else if(!valid||!a){
                        assert(!act&&mix==c.tone(level));
                    }else{
                        const float mapped=c.tone_low+(c.tone_high-c.tone_low)*std::min(1.0f,((act_db-c.act.low)*c.act.inverse)/float(c.act.segments));
                        const float combined=0.5f*std::clamp(level,c.tone_low,c.tone_high)+0.5f*mapped;
                        assert(act==ref.tone(mapped)&&mix==ref.tone(combined));
                        assert(act>=100&&act<=4000&&mix>=100&&mix<=4000);
                        assert(act>=previous);previous=act;
                    }
                    assert(!c.sound_tone(level,act_db,3));
                    ++cases;
                }
            }
        }
        for(uint8_t m=0;m<3;++m){
            assert(!c.sound_tone(std::numeric_limits<float>::infinity(),30.0f,m));
            assert(!c.sound_tone(std::numeric_limits<float>::quiet_NaN(),30.0f,m));
        }
        const auto quiet=c.act.low+0.25f/c.act.inverse;
        assert(!c.act.count(quiet)&&c.sound_tone(-45,quiet,1)!=0);
        assert(c.sound_tone(-45,c.act.low,2)==c.tone(-45));
        using namespace neptun_indicator::rf_diag;
        for(unsigned m=0;m<4;++m)for(unsigned hz=0;hz<=4000;++hz){
            const auto packed=tone_diag(137,m,hz);
            assert(dsp_timing(packed)==137&&tone_mode(packed)==m&&tone_hz(packed)==hz);
        }
        assert(dsp_timing(tone_diag(65536,3,5000))==65535&&tone_hz(tone_diag(0,3,5000))==4095);
        // The production State projects all modes through the same result
        // and does not alter any non-audio measurement or status field.
        f::State states[4];
        for(auto& state:states)assert(state.configure(cfg,0,7000000000LL)&&state.set_running(true));
        unsigned differing=0;
        for(unsigned k=1;k<=2048;++k){
            fractional_moments::Block b{};
            const uint32_t x=4096u+k%4096u,y=x+(k%64u)*128u;
            b.count=2048;b.sum_envelope=(x+y)*1024u;b.peak_power=y*y;
            b.sum_power=b.sum_envelope_squared=(uint64_t(x)*x+uint64_t(y)*y)*1024u;
            w::IndicatorResult result[4]{};
            for(uint8_t m=0;m<4;++m){
                f::Context context{true,5000000};
                context.sound_mode=m;
                assert(states[m].measure(states[m].ticket(),k,{true,k,uint64_t(k)*1000,1000},b,5000000,context,result[m]));
            }
            for(unsigned m=1;m<4;++m){
                const auto& a=result[0];const auto& v=result[m];
                assert(a.profile==v.profile&&a.channel==v.channel&&a.sequence==v.sequence&&
                    a.end_ticks==v.end_ticks&&a.ticks_per_second==v.ticks_per_second&&
                    a.quality==v.quality&&a.unit==v.unit&&
                    (a.valid_mask&~64u)==(v.valid_mask&~64u)&&
                    a.primary_db10==v.primary_db10&&a.secondary_db10==v.secondary_db10&&
                    a.absolute_db10==v.absolute_db10&&a.primary_count==v.primary_count&&
                    a.secondary_count==v.secondary_count);
                if(m==3)assert(!v.tone_hz&&!(v.valid_mask&64u));
                else if(a.tone_hz!=v.tone_hz)++differing;
            }
        }
        assert(differing>0);
        std::printf("A09_SOUND_MODES_HOST_PASS cases=%u measurements=2048 differing=%u\n",cases,differing);
        std::puts("A09_MUT_PROJECTION_HOST_PASS cases=2048");
    }
    // One physical timestamp, independent logical channel identities and
    // rolling AVG history. Use the actual producer/client and native State.
    {
        uint8_t bytes[512]{};w::SharedWindow win(bytes,512);
        w::IndicatorClient client(win);w::IndicatorProducer producer(win);
        assert(client.open(7)&&producer.open(7));
        f::State state[6];visit_average::Average avg[6];
        for(unsigned j=0;j<6;++j){
            auto cfg=seed;cfg.id=9+j;cfg.audio=true;
            assert(state[j].configure(cfg,0,7000000000LL)&&state[j].set_running(true));
        }
        uint64_t seq=0;
        for(unsigned pass=1;pass<=256;++pass){
            fractional_moments::Block block{};
            const uint32_t x=4096u+pass*4,y=x+128;
            block.count=2048;block.sum_envelope=(x+y)*1024u;block.peak_power=y*y;
            block.sum_power=block.sum_envelope_squared=(uint64_t(x)*x+uint64_t(y)*y)*1024u;
            const auto original=bt::Stamp{true,uint64_t(pass)*5,uint64_t(pass)*5000,1000};
            uint32_t neutral_act=0;
            for(unsigned j=0;j<6;++j){
                const w::IndicatorRequest request{7,9+j,99900000,100100000};
                assert(client.submit(request));w::IndicatorRequest accepted{};assert(producer.accept(accepted));
                f::Context context{true,5000000};context.average=&avg[j];context.average_depth=4;context.sound_mode=3;
                context.track_rise=true;
                assert(f::serve_accepted(producer,accepted,state[j],seq,context,
                    [&](fractional_moments::Block& out){
                        out=block;
                        if(pass==90&&j==2){
                            out.sum_envelope*=4;out.sum_power*=16;
                            out.sum_envelope_squared*=16;out.peak_power*=16;
                        }
                        return bt::Capture::Complete;
                    },
                    [&](){return original;}));
                w::IndicatorResult actual{};w::Status status=w::Status::Fault;
                assert(client.collect(true,actual,status)&&status==w::Status::Complete);
                assert(actual.profile==7&&actual.channel==9+j&&actual.sequence==seq&&
                    actual.end_ticks==original.end_ticks&&!actual.tone_hz&&!(actual.valid_mask&64u));
                if(j==0)neutral_act=actual.secondary_count;
                if(pass==90){
                    if(j==2)assert(actual.secondary_count>neutral_act);
                    else assert(actual.secondary_count==neutral_act);
                }
            }
        }
        assert(seq==1536&&client.close(true)&&producer.close(true));
        std::puts("A09_SHARED_STAMP_WIRE_HOST_PASS observations=1536");
    }
    // Fully contained BURST has no within-block edge. Exercise the
    // production State and compare every AVG/audio field with the old path.
    {
        unsigned cases=0;
        for(uint8_t mode=0;mode<4;++mode){
            auto cfg=seed;cfg.audio=true;cfg.max_age_us=100000;
            cfg.avg_scale.low=-80;cfg.act_scale.low=-80;
            cfg.tone_scale.squelch=-100;
            f::State old,fast;
            for(auto st:{&old,&fast})
                assert(st->configure(cfg,0,7000000000LL)&&st->set_running(true));
            visit_average::Average a,b;
            uint64_t seq=0;
            auto trial=[&](uint32_t x,uint32_t y,uint64_t us,bool rises,
                           int32_t offset=0,uint32_t rate=5000000,bool enabled=true){
                constexpr uint32_t half=1024;
                fractional_moments::Block m{};
                m.count=2*half;m.sum_envelope=(x+y)*half;
                m.sum_power=m.sum_envelope_squared=(uint64_t(x)*x+uint64_t(y)*y)*half;
                m.peak_power=std::max(x,y)*std::max(x,y);
                f::Context ctx{true,5000000};
                ctx.sound_mode=mode;ctx.average_depth=8;ctx.average=&a;
                const bt::Stamp stamp{true,us/1000,us,1000};
                w::IndicatorResult base{},next{};
                ++seq;
                assert(old.measure(old.ticket(),seq,stamp,m,rate,ctx,base));
                ctx.average=&b;ctx.track_rise=enabled;ctx.rise_offset_hz=offset;
                assert(fast.measure(fast.ticket(),seq,stamp,m,rate,ctx,next));
                assert(next.primary_count==base.primary_count&&next.primary_db10==base.primary_db10&&
                       next.absolute_db10==base.absolute_db10&&next.tone_hz==base.tone_hz&&
                       (next.valid_mask&~34u)==(base.valid_mask&~34u));
                if(rises) assert(next.secondary_count>base.secondary_count&&next.primary_count>0);
                else assert(next.secondary_count==base.secondary_count&&next.secondary_db10==base.secondary_db10&&
                            next.valid_mask==base.valid_mask);
                ++cases;
            };
            trial(512,512,5000,false);              // first reference
            trial(550,550,10000,false);             // small noise step
            trial(5120,5120,15000,true);            // full burst, no mixed samples
            trial(5120,5120,20000,false);           // no retrigger on CW
            trial(512,512,25000,false);             // falling edge excluded
            trial(512,5120,30000,false);            // original within-block ACT remains
            trial(512,512,35000,false);
            trial(5120,5120,40000,false,12000);      // RF geometry changed
            trial(512,512,45000,false,12000);
            trial(5120,5120,50000,false,12000,2500000); // DSP rate changed
            trial(512,512,55000,false,12000,2500000);
            trial(5120,5120,175000,false,12000,2500000); // stale reference
            trial(512,512,180000,false,0,5000000,false); // tiled path resets
            trial(5120,5120,185000,false);          // first full-band block
            trial(512,512,190000,false);
            fast.clear_rise();                      // recovery from rejected capture
            trial(5120,5120,195000,false);
            trial(512,512,200000,false);
            assert(old.reset_measurement()&&fast.reset_measurement());
            a.reset();b.reset();
            trial(5120,5120,205000,false);           // gain reset
            trial(512,512,210000,false);
            for(auto st:{&old,&fast})assert(st->set_running(false)&&st->set_running(true));
            a.reset();b.reset();
            trial(5120,5120,215000,false);           // new session
        }
        std::printf("ACT_RISE_NATIVE_PASS cases=%u\n",cases);
    }

    {
        auto cfg=seed;cfg.audio=false;cfg.max_age_us=100000;
        cfg.avg_scale.low=-80;cfg.act_scale.low=-80;
        f::State st; assert(st.configure(cfg,0,7000000000LL)&&st.set_running(true));
        auto block=[](uint32_t x){
            fractional_moments::Block m{};
            m.count=1898;m.sum_envelope=x*m.count;m.peak_power=x*x;
            m.sum_power=m.sum_envelope_squared=uint64_t(m.peak_power)*m.count;
            return m;
        };
        f::Context ctx{true,5000000};ctx.track_rise=true;ctx.sound_mode=3;
        unsigned n=0;
        auto pair=[&](uint32_t x,uint32_t y){
            auto a=block(x),b=block(y);
            assert(fractional_moments::merge(a,b,a)&&a.count==3796);
            ++n;w::IndicatorResult r{};assert(st.measure(st.ticket(),n,{true,n,n*1000u,1000},a,5000000,ctx,r));
            assert(!r.tone_hz);return r;
        };
        const auto floor=pair(512,512),first=pair(5120,512);
        pair(512,512);
        const auto second=pair(512,5120);
        assert(first.primary_count>floor.primary_count&&first.secondary_count>floor.secondary_count);
        assert(first.primary_db10==second.primary_db10&&first.secondary_db10==second.secondary_db10);
        pair(5120,5120);
        const auto carrier=pair(5120,5120);
        assert(carrier.secondary_count==floor.secondary_count&&carrier.primary_count>floor.primary_count);
        std::puts("SOLO_RX_AVG_ACT_PASS: burst in both slots, steady carrier, MUT");
    }
    std::printf("A09_NATIVE_FP32_WIRE_DIFFERENTIAL_PASS cases=%u\n",checks);
}
