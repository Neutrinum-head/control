// SPDX-License-Identifier: GPL-2.0-or-later
#include "profile_setup_wire.hpp"
#include "band_plan.hpp"
#include "target_state.hpp"
#include "scale_calibration.hpp"
#include "profile_storage.hpp"
#include <vector>
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace neptun_indicator;
namespace cfg=profile_setup;
int main(){
    // Independent pre-HARMONY UI oracle, including invalid page fallback
    // and extreme encoder inputs. All original wire tests remain.
    for(bool settings:{false,true})for(unsigned page=0;page<256;++page){
        const auto old=settings?(page==0?1:page==1?8:page==8?3:page==3?4:page==4?9:page==9?5:0):
            (page==7?6:page==6?0:page==0?2:7);
        assert(neptun_indicator::menu_routes::next(settings,page)==unsigned(old));
    }
    for(int count=1;count<=32;++count)for(int v=0;v<count;++v){
        for(int d=-128;d<=128;++d)
            assert(neptun_indicator::menu_routes::wrap(v,d,count)==(v+d%count+count)%count);
        for(int d:{INT32_MIN,INT32_MAX})
            assert(neptun_indicator::menu_routes::wrap(v,d,count)==(v+d%count+count)%count);
    }
    std::puts("A09_HARMONY_MENU_EXACT_PASS");
    channel::Settings s{};
    s.profile_generation=0x100000007ULL;s.id=0x200000009ULL;
    s.range={4999000000LL,5001000000LL};s.max_age_us=1234567;
    s.mode=channel::Mode::Guard;s.audio=true;
    s.response={{0.17,0.43},{0.011,0.12}};
    s.background={2.3,0.61};s.comparison={7.3,1.1};s.peak={0.081,0.14};
    s.avg_scale={-92.1,1.5,0.25,60};s.act_scale={-83.7,0.5,0.75,60};
    s.tone_scale={-75,4,320,2210,-68};
    const cfg::Identity id{0x123456789ULL,5,12,false,{2,2,3}};
    uint8_t packet[cfg::bytes],copy[cfg::bytes];
    auto edge=s;edge.range={6999500000LL,7000500000LL};
    assert(!cfg::encode(packet,id,edge,0,7000000000LL));
    assert(cfg::encode(packet,id,edge,0,int64_t(band_plan::cal_edge_hz)));
    channel::Settings edge_back{};
    assert(cfg::decode(packet,id,edge_back,0,int64_t(band_plan::cal_edge_hz)));
    assert(edge_back.range.start==edge.range.start&&edge_back.range.stop==edge.range.stop);
    ++edge.range.stop;
    assert(!cfg::encode(packet,id,edge,0,int64_t(band_plan::cal_edge_hz)));
    assert(cfg::encode(packet,id,s,0,7000000000LL));
    const double original_order[]={s.response.avg.attack,s.response.avg.release,s.response.act.attack,s.response.act.release,
        s.background.rise,s.background.fall,s.comparison.threshold_db,s.comparison.hysteresis_db,
        s.peak.hold,s.peak.release,s.avg_scale.low,s.avg_scale.step,s.avg_scale.hysteresis,
        s.act_scale.low,s.act_scale.step,s.act_scale.hysteresis,s.tone_scale.low,s.tone_scale.high,
        s.tone_scale.min_hz,s.tone_scale.max_hz,s.tone_scale.squelch};
    for(size_t i=0;i<21;++i){uint8_t expected[8];cfg::put_double(expected,original_order[i]);
        assert(std::memcmp(packet+64+8*i,expected,8)==0);}
    uint8_t reference[cfg::bytes]{};
    reference[0]=cfg::ready;reference[1]='N';reference[2]='C';reference[3]=1;
    neptun_ipc::put32(reference+4,id.index);neptun_ipc::put32(reference+8,id.count);
    neptun_ipc::put64(reference+12,id.epoch);neptun_ipc::put64(reference+20,s.profile_generation);
    neptun_ipc::put64(reference+28,s.id);neptun_ipc::put64(reference+36,uint64_t(s.range.start));
    neptun_ipc::put64(reference+44,uint64_t(s.range.stop));neptun_ipc::put64(reference+52,s.max_age_us);
    reference[60]=uint8_t(s.mode);reference[61]=s.audio;
    for(unsigned i=0;i<21;++i){uint64_t bits;std::memcpy(&bits,&original_order[i],8);neptun_ipc::put64(reference+64+8*i,bits);}
    neptun_ipc::put32(reference+232,s.avg_scale.segments);neptun_ipc::put32(reference+236,s.act_scale.segments);
    reference[240]=id.audio_clock;reference[241]=id.rf.rate;reference[242]=id.rf.dc;reference[243]=id.rf.average;
    neptun_ipc::put32(reference+252,neptun_ipc::checksum(reference+1,251));
    assert(std::memcmp(packet,reference,sizeof packet)==0);
    std::puts("A08_GROUPED_WIRE_REFERENCE_PASS");
#if defined(NEPTUN_INDICATOR_WIRE_V1)
    {
        // Independent v1 byte oracle above stays unchanged. Recomputed
        // CRC cannot admit v2 or any reserved byte in the v1-only image.
        uint8_t bad[cfg::bytes];
        channel::Settings result{};
        for(unsigned off=244;off<252;++off)for(unsigned bit=0;bit<8;++bit){
            std::memcpy(bad,reference,sizeof bad);bad[off]^=uint8_t(1u<<bit);
            neptun_ipc::put32(bad+252,neptun_ipc::checksum(bad+1,251));
            assert(!cfg::decode(bad,cfg::identity(bad),result,0,7000000000LL));
        }
        std::memcpy(bad,reference,sizeof bad);bad[3]=2;
        neptun_ipc::put32(bad+244,12000000);neptun_ipc::put32(bad+248,0x11223344u);
        neptun_ipc::put32(bad+252,neptun_ipc::checksum(bad+1,251));
        assert(!cfg::decode(bad,cfg::identity(bad),result,0,7000000000LL));
        uint8_t accepted[cfg::bytes];
        cfg::ack(accepted,id,true);assert(cfg::accept_ack(accepted,id));
        for(unsigned off=25;off<33;++off)for(unsigned bit=0;bit<8;++bit){
            std::memcpy(bad,accepted,sizeof bad);bad[off]^=uint8_t(1u<<bit);
            neptun_ipc::put32(bad+252,neptun_ipc::checksum(bad+1,251));
            assert(!cfg::accept_ack(bad,id));
        }
        std::memcpy(bad,accepted,sizeof bad);bad[3]=2;
        neptun_ipc::put32(bad+252,neptun_ipc::checksum(bad+1,251));
        assert(!cfg::accept_ack(bad,id));
        std::puts("A09_INDICATOR_V1_ROLE_ISOLATION_HOST_PASS cases=130");
    }
#else
    {
        auto cal_settings=s;cal_settings.mode=channel::Mode::Manual;
        cfg::Identity cal_id{9,0,1,true,{0,0,0},12000000,0x11223344u};
        uint8_t cal_packet[cfg::bytes],mutated[cfg::bytes];
        channel::Settings cal_decoded{};
        assert(cfg::encode(cal_packet,cal_id,cal_settings,0,7000000000LL)&&cal_packet[3]==2);
        assert(cfg::identity(cal_packet).usable_hz==cal_id.usable_hz&&
               cfg::identity(cal_packet).response_id==cal_id.response_id);
        assert(cfg::decode(cal_packet,cal_id,cal_decoded,0,7000000000LL));
        auto wrong=cal_id;wrong.response_id=0;wrong.usable_hz=0;
        assert(!cfg::decode(cal_packet,wrong,cal_decoded,0,7000000000LL));
        for(unsigned off=244;off<252;++off)for(unsigned bit=0;bit<8;++bit){
            std::memcpy(mutated,cal_packet,sizeof mutated);mutated[off]^=uint8_t(1u<<bit);
            neptun_ipc::put32(mutated+252,neptun_ipc::checksum(mutated+1,251));
            assert(!cfg::decode(mutated,cal_id,cal_decoded,0,7000000000LL));
        }
        assert(!cfg::encode(mutated,cal_id,s,0,7000000000LL));
        wrong=cal_id;wrong.usable_hz=20000001;
        assert(!cfg::encode(mutated,wrong,cal_settings,0,7000000000LL));
        wrong=cal_id;wrong.count=2;
        assert(!cfg::encode(mutated,wrong,cal_settings,0,7000000000LL));
        cfg::ack(cal_packet,cal_id,true);assert(cfg::accept_ack(cal_packet,cal_id));
        for(unsigned off=25;off<33;++off)for(unsigned bit=0;bit<8;++bit){
            std::memcpy(mutated,cal_packet,sizeof mutated);mutated[off]^=uint8_t(1u<<bit);
            neptun_ipc::put32(mutated+252,neptun_ipc::checksum(mutated+1,251));
            assert(!cfg::accept_ack(mutated,cal_id));
        }
        std::puts("A09_MEASURED_CAL_PRIVATE_SETUP_HOST_PASS");
    }
#endif
    // Native metrics selection must exactly equal the old copy-and-set path.
    // Normal profile/SD encoding must still preserve false as well as true.
    auto silent=s;silent.audio=false;
    assert(cfg::encode(copy,id,silent,0,7000000000LL)&&copy[61]==0);
    uint8_t metrics[cfg::bytes];
    assert(cfg::encode_bytes(metrics,id,silent,0,7000000000LL,true));
    assert(!silent.audio&&std::memcmp(metrics,reference,sizeof metrics)==0);
    silent.response.avg.attack=0;
    assert(!cfg::encode_bytes(metrics,id,silent,0,7000000000LL,true));
    assert(!silent.audio);
    std::puts("A09_NATIVE_TONE_OVERRIDE_BYTE_EXACT_PASS");
    // Same validated wire dialect, only the existing audio field changes
    // for silent owners. Never change the stored profile or invalid inputs.
    for(bool preference:{false,true}){
        auto configured=s;configured.audio=preference;
        auto expected=configured;expected.audio=false;
        uint8_t suppressed[cfg::bytes],oracle[cfg::bytes];
        assert(cfg::encode(oracle,id,expected,0,7000000000LL));
        assert(cfg::encode_bytes(suppressed,id,configured,0,7000000000LL,false,true));
        assert(!std::memcmp(suppressed,oracle,sizeof oracle)&&configured.audio==preference);
        channel::Settings decoded_silent{};
        assert(cfg::decode(suppressed,id,decoded_silent,0,7000000000LL)&&!decoded_silent.audio);
        assert(!cfg::encode_bytes(suppressed,id,configured,0,7000000000LL,true,true));
        configured.response.avg.attack=0;
        assert(!cfg::encode_bytes(suppressed,id,configured,0,7000000000LL,false,true));
    }
    std::puts("A09_SILENT_OWNER_TONE_SETUP_HOST_PASS");
    std::puts("A08_WIRE_FIELD_ORDER_PASS");
    channel::Settings decoded{};
    // The staging value itself is intentionally invalid. Every wire
    // field, including all 21 doubles, is independently checked below.
    const auto staging=settings_validation::zero_settings();
    assert(!settings_validation::valid(staging,0,7000000000LL));
    assert(staging.profile_generation==0&&staging.id==0&&staging.range.start==0&&
           staging.range.stop==0&&staging.max_age_us==0&&staging.mode==channel::Mode::Manual&&
           !staging.audio&&!staging.avg_scale.segments&&!staging.act_scale.segments);
    for(auto offset:settings_validation::field_offsets){
        uint64_t bits;std::memcpy(&bits,reinterpret_cast<const uint8_t*>(&staging)+offset,8);
        assert(bits==0);
    }
    assert(cfg::decode(packet,id,decoded,0,7000000000LL));
    assert(decoded.profile_generation==s.profile_generation&&decoded.id==s.id&&
           decoded.range.start==s.range.start&&decoded.range.stop==s.range.stop&&
           decoded.max_age_us==s.max_age_us&&decoded.mode==s.mode&&decoded.audio==s.audio&&
           decoded.avg_scale.segments==s.avg_scale.segments&&decoded.act_scale.segments==s.act_scale.segments);
    for(size_t i=0;i<sizeof settings_validation::field_offsets;++i){
        const auto offset=settings_validation::field_offsets[i];
        assert(std::memcmp(reinterpret_cast<const uint8_t*>(&decoded)+offset,&original_order[i],8)==0);
    }
    assert(cfg::encode(copy,id,decoded,0,7000000000LL)&&std::memcmp(copy,packet,sizeof copy)==0);
    std::puts("A09_ZERO_DECODE_FIELDS_HOST_PASS fields=30");
    settings_validation::CheckedSettings checked;
    assert(!checked.get(0,7000000000LL));
    assert(cfg::decode_checked(packet,id,checked,0,7000000000LL));
    assert(!checked.get(0,6999999999LL));
    target_state::State ordinary,optimized;
    assert(ordinary.configure(decoded,0,7000000000LL)&&optimized.configure(checked,0,7000000000LL));
    assert(ordinary.set_running(true)&&optimized.set_running(true));
    assert(ordinary.ticket().epoch==optimized.ticket().epoch);
    assert(cfg::encode(copy,id,optimized.settings(),0,7000000000LL)&&!std::memcmp(copy,packet,sizeof copy));
    for(size_t byte=0;byte<sizeof packet;++byte){
        for(unsigned bit=0;bit<8;++bit){
            packet[byte]^=uint8_t(1u<<bit);
            assert(!cfg::decode_checked(packet,id,checked,0,7000000000LL));
            assert(!checked.get(0,7000000000LL));
            assert(!optimized.configure(checked,0,7000000000LL));
            packet[byte]^=uint8_t(1u<<bit);
            assert(cfg::decode_checked(packet,id,checked,0,7000000000LL));
        }
    }
    std::puts("A09_CHECKED_SETUP_HOST_PASS cases=2048");
    std::memcpy(copy,packet,sizeof copy);
    for(unsigned offset:{43u,51u}){
        copy[offset]|=0x80;neptun_ipc::put32(copy+252,neptun_ipc::checksum(copy+1,251));
        assert(!cfg::decode(copy,id,decoded,0,7000000000LL));
        assert(decoded.range.start==s.range.start&&decoded.range.stop==s.range.stop);
        std::memcpy(copy,packet,sizeof copy);
    }
    const auto got=cfg::identity(packet);assert(got.rf.rate==2&&got.rf.dc==2&&got.rf.average==3);
    assert(!cfg::decode(packet,{id.epoch,id.index,id.count,false,{1,2,3}},decoded,0,7000000000LL));
    assert(cfg::encode(copy,id,decoded,0,7000000000LL));
    assert(std::memcmp(packet,copy,sizeof packet)==0);
    for(size_t i=0;i<sizeof packet;++i){
        packet[i]^=1;
        assert(!cfg::decode(packet,id,decoded,0,7000000000LL));
        assert(cfg::encode(copy,id,decoded,0,7000000000LL));
        packet[i]^=1;
        assert(std::memcmp(packet,copy,sizeof packet)==0);
    }
    assert(!cfg::decode(packet,{id.epoch+1,id.index,id.count},decoded,0,7000000000LL));
    assert(!cfg::decode(packet,{id.epoch,id.index+1,id.count},decoded,0,7000000000LL));
    assert(!cfg::decode(packet,{id.epoch,id.index,id.count+1},decoded,0,7000000000LL));
    packet[240]=1;neptun_ipc::put32(packet+252,neptun_ipc::checksum(packet+1,251));
    assert(!cfg::decode(packet,id,decoded,0,7000000000LL));
    s.response.avg.attack=0;assert(!cfg::encode(packet,id,s,0,7000000000LL));
    s.response.avg.attack=0.17;
    assert(cfg::encode(packet,id,s,0,7000000000LL));
    uint8_t shared[512]{};shared[0]=0x5a;
    cfg::Window window(shared,sizeof shared);
    assert(window.empty()&&window.publish(packet,0));
    assert(!window.empty()&&!window.publish(packet,0));
    assert(window.snapshot(copy,cfg::ready)&&std::memcmp(copy,packet,sizeof packet)==0);
    cfg::ack(copy,id,true);assert(window.publish(copy,cfg::ready));
    assert(window.snapshot(packet,cfg::acknowledged)&&cfg::accept_ack(packet,id));
    assert(!cfg::accept_ack(packet,{id.epoch+1,id.index,id.count,false,id.rf}));
    assert(!cfg::accept_ack(packet,{id.epoch,id.index,id.count,false,{2,2,2}}));
    assert(window.clear_ack()&&window.empty()&&shared[0]==0x5a);
    cfg::ack(packet,id,false);assert(!cfg::accept_ack(packet,id));
    // Differential validation, including values that are never valid UI input.
    double* fields[]={&s.response.avg.attack,&s.response.avg.release,&s.response.act.attack,&s.response.act.release,
        &s.background.rise,&s.background.fall,&s.comparison.threshold_db,&s.comparison.hysteresis_db,
        &s.peak.hold,&s.peak.release,&s.avg_scale.low,&s.avg_scale.step,&s.avg_scale.hysteresis,
        &s.act_scale.low,&s.act_scale.step,&s.act_scale.hysteresis,&s.tone_scale.low,&s.tone_scale.high,
        &s.tone_scale.min_hz,&s.tone_scale.max_hz,&s.tone_scale.squelch};
    const double probes[]={-std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::max(),-100,-1,-0.0,0.0,
        std::numeric_limits<double>::denorm_min(),0.1,0.5,1,10,100,std::numeric_limits<double>::max(),
        std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()};
    unsigned compared=0;
    uint64_t random_bits=0x94d049bb133111ebULL;
    for(unsigned i=0;i<65536;++i){
        random_bits^=random_bits<<13;random_bits^=random_bits>>7;random_bits^=random_bits<<17;
        double x;std::memcpy(&x,&random_bits,sizeof x);
        const bool finite=std::isfinite(x);
        assert(settings_validation::finite(x)==finite);
        assert(settings_validation::positive(x)==(finite&&x>0));
        assert(settings_validation::nonnegative(x)==(finite&&x>=0));
        assert(settings_validation::field_bits_valid(random_bits,false,false)==finite);
        assert(settings_validation::field_bits_valid(random_bits,true,false)==(finite&&x>0));
        assert(settings_validation::field_bits_valid(random_bits,false,true)==(finite&&x>=0));
    }
    for(double x:probes){
        uint64_t u;std::memcpy(&u,&x,sizeof u);
        assert(settings_validation::field_bits_valid(u,false,false)==std::isfinite(x));
        assert(settings_validation::field_bits_valid(u,true,false)==(std::isfinite(x)&&x>0));
        assert(settings_validation::field_bits_valid(u,false,true)==(std::isfinite(x)&&x>=0));
    }
    std::puts("A09_FIELD_CLASSIFICATION_HOST_PASS cases=196653");
    for(auto* field:fields){
        const double saved=*field;
        for(double probe:probes){*field=probe;
            assert(settings_validation::compact(s,0,7000000000LL)==channel::valid(s,0,7000000000LL));++compared;}
        *field=saved;
    }
    for(unsigned i=0;i<21;++i){
        double* field=fields[i];const double saved=*field;
        uint64_t base_bits;std::memcpy(&base_bits,field,sizeof base_bits);
        for(unsigned j=0;j<64;++j){
            const uint64_t changed=base_bits^(uint64_t(1)<<j);
            std::memcpy(field,&changed,sizeof changed);
            assert(settings_validation::compact(s,0,7000000000LL)==channel::valid(s,0,7000000000LL));++compared;
        }
        *field=saved;
    }
    for(unsigned i=0;i<65536;++i){
        random_bits^=random_bits<<13;random_bits^=random_bits>>7;random_bits^=random_bits<<17;
        auto* field=fields[i%21];const double saved=*field;
        std::memcpy(field,&random_bits,sizeof random_bits);
        assert(settings_validation::compact(s,0,7000000000LL)==channel::valid(s,0,7000000000LL));++compared;
        *field=saved;
    }
    for(auto segments:{0u,1u,60u,UINT32_MAX}){
        s.avg_scale.segments=segments;
        assert(settings_validation::compact(s,0,7000000000LL)==channel::valid(s,0,7000000000LL));++compared;
    }
    std::printf("A08_COMPACT_VALIDATOR_EQUIVALENCE_PASS %u\n",compared);
#if defined(NEPTUN_A09_M4_COMPACT_SETUP) || defined(NEPTUN_A09_M4_SETUP_ONCE)
    {
        // Valid checksum must not turn a malformed settings record into
        // an accepted configuration. Check all binary64 fields against
        // the independent full validator, not the compact classifier.
        auto base=s;base.avg_scale.segments=60;
        uint8_t canonical[cfg::bytes],mutated[cfg::bytes],encoded[cfg::bytes];
        assert(cfg::encode(canonical,id,base,0,7000000000LL));
        unsigned checks=0;
        uint64_t random=0xa34b61cd59ef7812ULL;
        for(unsigned field=0;field<21;++field){
            const uint64_t original=neptun_ipc::get64(canonical+64+8*field);
            for(unsigned i=0;i<2112;++i){
                random^=random<<13;random^=random>>7;random^=random<<17;
                const uint64_t bits=i<64?original^(uint64_t(1)<<i):random;
                auto expected=base;
                std::memcpy(reinterpret_cast<uint8_t*>(&expected)+settings_validation::field_offsets[field],&bits,8);
                const bool valid=channel::valid(expected,0,7000000000LL);
                std::memcpy(mutated,canonical,sizeof canonical);
                neptun_ipc::put64(mutated+64+8*field,bits);
                neptun_ipc::put32(mutated+252,neptun_ipc::checksum(mutated+1,251));
                auto ordinary=base;
                settings_validation::CheckedSettings checked;
                assert(cfg::decode_checked(canonical,id,checked,0,7000000000LL));
                assert(cfg::decode(mutated,id,ordinary,0,7000000000LL)==valid);
                assert(cfg::decode_checked(mutated,id,checked,0,7000000000LL)==valid);
                const auto* accepted=checked.get(0,7000000000LL);
                assert(bool(accepted)==valid);
                assert(cfg::encode(encoded,id,ordinary,0,7000000000LL));
                assert(!std::memcmp(encoded,valid?mutated:canonical,sizeof encoded));
                if(valid){
                    assert(cfg::encode(encoded,id,*accepted,0,7000000000LL));
                    assert(!std::memcmp(encoded,mutated,sizeof encoded));
                }
                ++checks;
            }
        }
        std::printf("A09_M4_SETUP_EXACT_HOST_PASS cases=%u\n",checks);
    }
#endif
    channel::Settings scales{};
    namespace cal=scale_calibration;
#if defined(NEPTUN_A09_M0_NUMERIC)
    {
        // Independent pre-candidate binary64 conversion and native
        // comparison oracles, including output ownership on rejection.
        unsigned long long checks=0;
        uint64_t seed=0x5df123ad;
        auto number=[](uint64_t u){double x;std::memcpy(&x,&u,8);return x;};
        auto check=[&](double x){
            for(bool rounded:{false,true}){
                int a=123,b=123;
                const double q=rounded?std::round(x):x;
                uint64_t u;std::memcpy(&u,&q,8);
                const bool ok=u<(u>>63?0xc1e0000000200000ULL:0x41e0000000000000ULL);
                if(ok)b=int(q);
                assert(cal::checked_integer(x,rounded,a)==ok&&a==b);++checks;
            }
        };
        auto neighbors=[&](double x){
            check(x);check(std::nextafter(x,std::numeric_limits<double>::infinity()));
            check(std::nextafter(x,-std::numeric_limits<double>::infinity()));
        };
        for(int i=-32769;i<=32769;++i)for(double off:{0.,0.5,-0.5})neighbors(i+off);
        const double inf=std::numeric_limits<double>::infinity();
        const double imin=double(std::numeric_limits<int>::min()),imax=double(std::numeric_limits<int>::max());
        for(double x:{0.,-0.,0.5,-0.5,imax,imin,imax+0.5,imin-0.5,imin-1.,inf,-inf,
                      std::numeric_limits<double>::quiet_NaN()})neighbors(x);
        for(unsigned i=0;i<1048576;++i){
            seed=seed*6364136223846793005ULL+1;const double x=number(seed);check(x);
            seed=seed*6364136223846793005ULL+1;const double y=number(seed);
            if(!std::isnan(x)&&!std::isnan(y)){
                assert(settings_validation::ordered_less(x,y)==(x<y));
                assert(settings_validation::ordered_less(y,x)==(y<x));
                assert(!settings_validation::ordered_less(x,x));checks+=3;
            }
        }
        for(double a:{0.,-0.,1.,-1.,inf,-inf})for(double b:{0.,-0.,1.,-1.,inf,-inf}){
            assert(settings_validation::ordered_less(a,b)==(a<b));++checks;
        }
        std::printf("A09_M0_EXACT_NUMERIC_HOST_PASS checks=%llu\n",checks);
    }
#endif
    cal::Noise z{};
    for(unsigned i=0;i<31;++i)z.observe(-520,-396,true);
    assert(!z.ready()&&!z.apply(scales));
    z.observe(-510,-390,true);assert(z.ready()&&z.apply(scales));
    assert(scales.avg_scale.low==-50&&scales.act_scale.low==-38);
    assert(std::abs(cal::high(scales.avg_scale))<1e-9&&std::abs(cal::high(scales.act_scale))<1e-9);
    assert(neptun_indicator::led({true,-51},scales.avg_scale).lit==0);
    assert(neptun_indicator::led({true,0},scales.avg_scale).lit==60);
    assert(cal::bounds(scales.avg_scale,-50,-2.5)&&std::abs(cal::high(scales.avg_scale)+2.5)<1e-9);
    assert(!cal::bounds(scales.avg_scale,-2,-2.5));
    z.observe(-510,-390,false);assert(!z.ready()&&!z.apply(scales));
    std::puts("A08_SCALE_CALIBRATION_HOST_PASS");
    namespace st=profile_storage;
    profiles::Entry source[1]{},target[1]{};
    profiles::Profile p{},q{};p.entries=source;p.capacity=1;p.count=1;
    q.entries=target;q.capacity=1;
    p.generation=s.profile_generation;p.revision=17;assert(p.name.assign("Lab"));
    s.avg_scale.segments=60;
    source[0].settings=s;assert(source[0].name.assign("CW"));
    source[0].enabled=true;source[0].lna=32;source[0].vga=24;source[0].amp=true;
    source[0].settle_ms=15;source[0].rf={2,2,3};
    std::vector<uint8_t> bytes;
    struct Reader {const std::vector<uint8_t>* data;size_t pos;};
    auto wr=[](void* ctx,const uint8_t* b,size_t n){auto& v=*static_cast<std::vector<uint8_t>*>(ctx);v.insert(v.end(),b,b+n);return true;};
    auto rd=[](void* ctx,uint8_t* b,size_t n){auto& r=*static_cast<Reader*>(ctx);
        if(r.pos>r.data->size()||n>r.data->size()-r.pos)return false;
        std::memcpy(b,r.data->data()+r.pos,n);r.pos+=n;return true;};
    uint32_t a=0,b=0;assert(st::encode(p,&bytes,wr,a));
    auto check=[&](uint64_t n){Reader r{&bytes,0};return st::decode(q,n,&r,rd,b);};
    assert(check(bytes.size())&&a==b&&q.revision==17&&q.name.text()=="Lab");
    assert(target[0].name.text()=="CW"&&target[0].enabled&&target[0].amp&&target[0].lna==32&&target[0].vga==24&&target[0].settle_ms==15);
    assert(target[0].rf.rate==2&&target[0].rf.dc==2&&target[0].rf.average==3);
    std::vector<uint8_t> roundtrip;assert(st::encode(q,&roundtrip,wr,b)&&roundtrip==bytes);
    for(size_t i=0;i<bytes.size();++i){bytes[i]^=1;assert(!check(bytes.size()));bytes[i]^=1;}
    for(size_t i=0;i<bytes.size();++i)assert(!check(i));
    assert(!check(bytes.size()+1)&&check(bytes.size()));
    {
        profiles::Entry e[2]{source[0],source[0]},decoded[2]{};
        auto pair=p;pair.entries=e;pair.count=2;pair.capacity=2;
        e[1].settings.id=e[0].settings.id==UINT64_MAX?1:e[0].settings.id+1;
        std::vector<uint8_t> two;uint32_t digest=0;
        assert(st::encode(pair,&two,wr,digest));
        uint8_t duplicate[st::entry_bytes]{};
        e[1].settings.id=e[0].settings.id;
        assert(st::entry(duplicate,pair,1));
        std::memcpy(two.data()+st::header_bytes+st::entry_bytes,duplicate,sizeof duplicate);
        auto dst=q;dst.entries=decoded;dst.capacity=2;
        Reader input{&two,0};
        assert(!st::decode(dst,two.size(),&input,rd,digest));
        assert(!profiles::valid(pair,st::lo,st::hi));
    }
    std::puts("A09_HARMONY_PROFILE_CROSS_RECORD_PASS");
    std::puts("A08_PROFILE_STORAGE_HOST_PASS");
    std::puts("A08_PROFILE_SETUP_WIRE_HOST_PASS");
}
