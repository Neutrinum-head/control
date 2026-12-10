#include "capture_bt.hpp"
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "bt_wire.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
using namespace neptun::bt;
int main(){
    assert(envelope_q4(0)==0&&envelope_q4(1600)==640&&envelope_q4(32768)==2896);
    IQ8 data[raw_samples]{};
    BleSync workspace;
    // Shared accumulator: two equal windows, exact Q8 mean/variance,
    // retain only the maximum completed 16-sample RF power average.
    {
        CaptureAccumulator acc{workspace};
        for(unsigned n=0;n<16;++n)assert(acc.push(0,0));
        for(unsigned n=0;n<16;++n)assert(acc.push(40,0));
        acc.finish_window();
        for(unsigned n=0;n<32;++n)assert(acc.push(20,0));
        acc.finish_window();
        const auto m=acc.finish();
        assert(!m.hits&&!m.clipped&&m.avg_q8==153600u&&m.act_q8==102400u&&m.rf_peak==1600u);
        assert(acc.count==64u&&acc.window_count==0u&&m.valid_samples==64u&&m.power_sum==38400u);
        assert(!acc.push(127,0));
    }
    // Existing detector entry point and shared-power entry point are equivalent.
    {
        BleSync direct,shared;
        assert(direct.configure(4000000u,4u)&&shared.configure(4000000u,4u));
        for(unsigned n=0;n<1024;++n){
            const IQ8 x{static_cast<int8_t>(int(n%31u)-15),static_cast<int8_t>(int(n%17u)-8)};
            const int32_t i=x.i,q=x.q;
            SyncLevel a{},b{};
            assert(direct.push(x,a)==shared.push_power(x,uint32_t(i*i+q*q),b));
            assert(a.sum==b.sum&&a.count==b.count);
        }
    }
    auto measure=[&](){return capture_level(workspace,[&](unsigned n){return data[n];});};
    auto r=measure();assert(!r.hits&&!r.clipped&&!r.rf_peak&&!r.avg_q8&&!r.act_q8&&r.valid_samples==398u&&!r.power_sum);
    const uint64_t pattern=(UINT64_C(0x8E89BED6)<<8)|0xAA;
    double phase=0;
    for(unsigned n=0;n<raw_samples;++n){
        const unsigned bit=n>=400?(n-400)/20:40;
        phase+=((bit<40&&((pattern>>bit)&1u))?1:-1)*0.0785398163397448;
        data[n]={static_cast<int8_t>(std::lround(60*std::cos(phase))),
                 static_cast<int8_t>(std::lround(60*std::sin(phase)))};
    }
    r=measure();assert(r.hits==1&&!r.clipped&&r.sum>0&&r.sum==r.peak&&r.rf_peak>0);
    const auto first=r;
    r=measure();assert(r.hits==first.hits&&r.sum==first.sum&&r.peak==first.peak);
    const IQ8 saved=data[0];
    data[0]={127,0};r=measure();assert(r.clipped&&!r.hits&&!r.rf_peak&&!r.avg_q8&&!r.act_q8);
    data[0]=saved;r=measure();assert(r.hits==first.hits&&r.sum==first.sum&&r.peak==first.peak);
    // Low amplitude test, same known synthetic lab waveform.
    for(auto& x:data){x.i=static_cast<int8_t>(std::lround(x.i/10.0));x.q=static_cast<int8_t>(std::lround(x.q/10.0));}
    r=measure();assert(r.hits==1&&!r.clipped&&r.sum>0&&r.sum<first.sum&&r.rf_peak>0&&r.rf_peak<first.rf_peak);
    for(auto& x:data)x={0,0};
    r=measure();assert(!r.hits&&!r.clipped);
    // Unmodulated in-band energy is visible but is not a BLE sync.
    for(auto& x:data)x={40,0};
    r=measure();assert(!r.hits&&!r.clipped&&r.rf_peak>=1500u&&r.rf_peak<=1700u&&r.avg_q8==409600u&&!r.act_q8&&r.valid_samples==398u&&r.power_sum==636800u);
    for(unsigned n=0;n<raw_samples;++n)data[n]={static_cast<int8_t>(n<raw_samples/2?0:40),0};
    r=measure();assert(!r.hits&&!r.clipped&&r.avg_q8>0&&r.act_q8>0);
    assert(r.avg_q8<409600u&&r.act_q8<r.avg_q8);
    auto native=[&](){return capture_level_fpga(workspace,[&](unsigned n){return data[n];});};
    for(auto& x:data)x={0,0};
    r=native();assert(!r.hits&&!r.clipped&&!r.avg_q8&&!r.act_q8&&!r.rf_peak);
    for(auto& x:data)x={40,0};
    r=native();assert(!r.hits&&!r.clipped&&r.avg_q8==409600u&&!r.act_q8&&r.rf_peak==1600u&&r.valid_samples==2034u&&r.power_sum==3254400u);
    for(unsigned n=0;n<raw_samples;++n)data[n]={static_cast<int8_t>(n<180?0:40),0};
    r=native();assert(!r.hits&&!r.clipped&&r.avg_q8>0&&r.act_q8>0);
    phase=0;
    for(unsigned n=0;n<raw_samples;++n){
        const unsigned bit=n>=400?(n-400)/4:40;
        phase+=((bit<40&&((pattern>>bit)&1u))?1:-1)*0.392699081698724;
        data[n]={static_cast<int8_t>(std::lround(60*std::cos(phase))),
                 static_cast<int8_t>(std::lround(60*std::sin(phase)))};
    }
    r=native();assert(r.hits==1&&!r.clipped&&r.sum>0&&r.sum==r.peak);
    data[0]={127,0};r=native();assert(r.clipped&&!r.hits&&!r.avg_q8&&!r.act_q8&&!r.rf_peak);
    uint8_t buf[512]{};
    neptun_bt_wire::Result out{};
    assert(!neptun_bt_wire::read(buf,1,out));
    assert(neptun_bt_wire::publish(buf,{1,1,560000,560000,false,3600,921600,1000,398,1432800}));
    assert(neptun_bt_wire::read(buf,1,out)&&out.sum==560000&&out.hits==1&&out.rf_peak==3600&&out.avg_q8==921600&&out.act_q8==1000&&out.valid_samples==398&&out.power_sum==1432800);
    assert(!neptun_bt_wire::read(buf,2,out));
    buf[neptun_bt_wire::offset+12]^=1;
    assert(!neptun_bt_wire::read(buf,1,out));
    assert(!neptun_bt_wire::publish(buf,{2,0,1,0,false}));
    assert(!neptun_bt_wire::publish(buf,{2,0,0,0,true,1}));
    assert(neptun_bt_wire::publish(buf,{2,0,0,0,false,1600,409600,0,398,636800}));
    assert(neptun_bt_wire::read(buf,2,out)&&out.rf_peak==1600&&!out.hits);
    buf[neptun_bt_wire::offset+21]^=1;
    assert(!neptun_bt_wire::read(buf,2,out));
    assert(!neptun_bt_wire::publish(buf,{2,0,0,0,true,0,1,0}));
    assert(!neptun_bt_wire::publish(buf,{2,0,0,0,false,0,8388609u,0}));
    assert(neptun_bt_wire::publish(buf,{2,0,0,0,false,1600,409600,0,398,636800}));
    buf[neptun_bt_wire::offset+24]^=1;assert(!neptun_bt_wire::read(buf,2,out));
    assert(neptun_bt_wire::publish(buf,{2,0,0,0,true}));
    assert(neptun_bt_wire::read(buf,2,out)&&out.clipped);
    assert(neptun_bt_wire::publish(buf,{3,12,12000,1000,false,1000,256000,0,2034,2034000}));
    assert(neptun_bt_wire::read(buf,3,out)&&out.hits==12);
    assert(!neptun_bt_wire::publish(buf,{3,13,13000,1000,false,1000,256000,0,2034,2034000}));
    assert(!neptun_bt_wire::publish(buf,{4,0,0,0,false,1600,409600,0,399,638400}));
    assert(!neptun_bt_wire::publish(buf,{4,0,0,0,false,1600,409601,0,398,636800}));
    assert(!neptun_bt_wire::publish(buf,{4,0,0,0,true,0,0,0,398,0}));
    assert(neptun_bt_wire::publish(buf,{4,0,0,0,false,1600,409600,0,398,636800}));
    buf[neptun_bt_wire::offset+36]^=1;assert(!neptun_bt_wire::read(buf,4,out));
    assert(neptun_bt_wire::publish(buf,{4,0,0,0,false,0,0,0,2034,0}));
    assert(neptun_bt_wire::read(buf,4,out)&&out.valid_samples==2034&&!out.power_sum);
    neptun_mod::Accumulator ma{};
    neptun_mod::View mv{},mr{};
    for(unsigned n=0;n<2048;++n)ma.push(40,0,1600,640);
    ma.finish(mv);assert(mv.count==2048&&mv.cv2==0&&mv.kurt==100&&mv.r1sq==100);
    assert(neptun_mod::valid(mv));
    assert((mv.iq[0]>>10)==63u&&(mv.iq[0]&1023u)==(16u*32u+21u)&&!mv.iq[1]);
    assert(neptun_bt_wire::publish_mod(buf,5,mv)&&neptun_bt_wire::read_mod(buf,5,mr));
    assert(mr.count==2048&&mr.kurt==100&&mr.r1sq==100);
    assert(!neptun_bt_wire::read_mod(buf,6,mr));
    buf[neptun_bt_wire::mod_offset+8]^=1;assert(!neptun_bt_wire::read_mod(buf,5,mr));
    ma.reset();
    for(unsigned n=0;n<2048;++n)ma.push(0,0,0,0);
    ma.finish(mv);assert(!mv.count&&neptun_mod::valid(mv));
    assert(neptun_bt_wire::publish_mod(buf,6,mv)&&neptun_bt_wire::read_mod(buf,6,mr)&&!mr.count);
    mv.count=1;assert(!neptun_bt_wire::publish_mod(buf,7,mv));
    ma.reset();
    for(unsigned n=0;n<2048;++n){const int a=n<1024?0:40;ma.push(a,0,uint32_t(a*a),uint32_t(a*16));}
    ma.finish(mv);assert(mv.cv2==100&&mv.kurt==200&&mv.r1sq==100);
    uint8_t bins[neptun_mod::cells]{};
    uint16_t sparse[neptun_mod::slots]{};
    for(unsigned k=0;k<64;++k)bins[k]=1;
    bins[999]=63;neptun_mod::compact(bins,sparse);
    unsigned strong=0,used=0;
    for(unsigned k=0;k<neptun_mod::slots;++k){if(sparse[k])++used;if((sparse[k]&1023u)==999u)++strong;}
    assert(used==neptun_mod::slots&&strong==1u);
    mv.iq[1]=mv.iq[0];assert(!neptun_mod::valid(mv));
    uint32_t rem=0,total=0;
    for(unsigned k=0;k<50;++k)total+=neptun_mod::fade_units(100,5000,rem);
    assert(total==255u&&rem==0u);
    assert(neptun_mod::fade_units(100,0,rem)==0u);
    assert(neptun_mod::fade_units(5000,5000,rem)==255u);
    assert(neptun_mod::phosphor_level(0)==0&&neptun_mod::phosphor_level(1)==1&&neptun_mod::phosphor_level(255)==8);
    assert(!neptun_mod::context_allowed(true,1,2,4999,5000,false));
    assert(neptun_mod::context_allowed(true,1,2,5000,5000,false));
    assert(!neptun_mod::context_allowed(true,1,2,9999,0,false));
    assert(!neptun_mod::context_allowed(true,1,1,0,5000,true));
    assert(neptun_mod::held(5,UINT32_MAX-4,20)&&!neptun_mod::held(15,UINT32_MAX-4,20));
    assert(neptun_mod::choose_zoom(1,10)==3&&neptun_mod::choose_zoom(1,45)==1&&neptun_mod::choose_zoom(1,91)==0);
    assert(neptun_mod::choose_zoom(0,1)==0&&neptun_mod::choose_zoom(4,1)==3);
    assert(neptun_mod::energy_weight(1)==1&&neptun_mod::energy_weight(419430)==4);
    assert(neptun_mod::rail_percent100(0,2048)==0&&neptun_mod::rail_percent100(2048,2048)==10000&&neptun_mod::rail_percent100(1,2048)==5);
    for(auto& x:data)x={10,0};
    ma.reset();const auto fixed=capture_level(workspace,[&](unsigned k){return data[k];},&ma,0);ma.finish(mv);
    ma.reset();const auto scaled=capture_level(workspace,[&](unsigned k){return data[k];},&ma,1);ma.finish(mr);
    assert(!fixed.clipped&&!scaled.clipped&&fixed.avg_q8==scaled.avg_q8&&fixed.act_q8==scaled.act_q8&&fixed.hits==scaled.hits);
    assert(mv.zoom==0&&mr.zoom==3&&mv.cv2==mr.cv2&&mv.kurt==mr.kurt&&mv.r1sq==mr.r1sq);
    assert((mv.iq[0]&1023u)!=(mr.iq[0]&1023u));
    data[0]={127,-128};data[2047]={0,127};ma.reset();
    const auto clipped=capture_level_fpga(workspace,[&](unsigned k){return data[k];},&ma,1);
    assert(clipped.clipped&&clipped.rail_pairs==2u&&!clipped.valid_samples);
    mv={};mv.rails=2;assert(neptun_bt_wire::publish_mod(buf,8,mv)&&neptun_bt_wire::read_mod(buf,8,mr)&&mr.rails==2&&!mr.count);
    mv.rails=2049;assert(!neptun_bt_wire::publish_mod(buf,8,mv));
    unsigned mode=99;for(unsigned k=0;k<5;++k){assert(neptun_bt_wire::publish_display(buf,9,k)&&neptun_bt_wire::read_display(buf,9,mode)&&mode==k);}
    assert(!neptun_bt_wire::read_display(buf,10,mode)&&!neptun_bt_wire::publish_display(buf,10,5));
    buf[neptun_bt_wire::display_offset+3]^=1;assert(!neptun_bt_wire::read_display(buf,9,mode));
    // Timing sidecar is isolated, sequenced, and cannot partially update output.
    {
        uint8_t perf_buf[512];
        for(auto& v:perf_buf)v=0xabu;
        neptun_bt_wire::PerfTicks timing{91,92};
        assert(!neptun_bt_wire::read_perf(perf_buf,1,timing)&&timing.rx==91&&timing.dsp==92);
        const uint32_t perf_ids[]={1,127,128,0x7fffffffu,UINT32_MAX};
        unsigned faults=0;
        for(auto id:perf_ids){
            neptun_bt_wire::publish_perf(perf_buf,id,{0,UINT32_MAX});
            assert(neptun_bt_wire::read_perf(perf_buf,id,timing)&&timing.rx==0&&timing.dsp==UINT32_MAX);
            assert(!neptun_bt_wire::read_perf(perf_buf,id-1,timing));
            for(unsigned k=0;k<sizeof(perf_buf);++k)
                if(k<neptun_bt_wire::perf_offset||k>=neptun_bt_wire::perf_offset+neptun_bt_wire::perf_bytes)assert(perf_buf[k]==0xabu);
            for(unsigned k=0;k<neptun_bt_wire::perf_bytes;++k)for(unsigned bit=0;bit<8;++bit){
                perf_buf[neptun_bt_wire::perf_offset+k]^=uint8_t(1u<<bit);timing={91,92};
                assert(!neptun_bt_wire::read_perf(perf_buf,id,timing)&&timing.rx==91&&timing.dsp==92);
                perf_buf[neptun_bt_wire::perf_offset+k]^=uint8_t(1u<<bit);++faults;
            }
        }
        assert(faults==960u);
        std::puts("BT04A_PERF02_WIRE_HOST_PASS faults=960");
    }
    neptun_mod::Settings set{},decoded{};uint8_t rec[neptun_mod::settings_bytes];uint32_t gen=0;
    assert(neptun_mod::encode_settings(rec,1,set)&&neptun_mod::decode_settings(rec,gen,decoded)&&gen==1&&decoded.scale==1);
    const auto same_settings=[](const neptun_mod::Settings& a,const neptun_mod::Settings& b){
        return a.mode==b.mode&&a.lna==b.lna&&a.vga==b.vga&&a.rate==b.rate&&
               a.ph==b.ph&&a.msg==b.msg&&a.scale==b.scale;
    };
    assert(same_settings(set,decoded));
    // Distinct valid sentinels expose partial writes on any rejected record.
    set={4,40,62,1,7,5,4};
    const neptun_mod::Settings sentinel{0,0,0,0,0,0,0};
    constexpr uint32_t sentinel_gen=0xA5A5A5A5u;
    const auto reject_unchanged=[&](){
        gen=sentinel_gen;decoded=sentinel;
        assert(!neptun_mod::decode_settings(rec,gen,decoded));
        assert(gen==sentinel_gen&&same_settings(decoded,sentinel));
    };
    static_assert(neptun_mod::settings_bytes==24,"settings record size");
    assert(neptun_mod::encode_settings(rec,1,set));
    unsigned corruptions=0;
    for(unsigned k=0;k<sizeof(rec);++k){
        for(unsigned bit=0;bit<8;++bit){
            const uint8_t mask=uint8_t(1u<<bit);
            rec[k]^=mask;reject_unchanged();rec[k]^=mask;
            ++corruptions;
        }
    }
    assert(corruptions==192u);
    assert(neptun_mod::decode_settings(rec,gen,decoded)&&gen==1u&&same_settings(set,decoded));
    // Valid generation extremes and the serial-number half-range boundary.
    const uint32_t generations[]={1u,2u,0x7FFFFFFFu,0x80000000u,0x80000001u,UINT32_MAX-1u,UINT32_MAX};
    for(const auto generation:generations){
        assert(neptun_mod::encode_settings(rec,generation,set));
        gen=sentinel_gen;decoded=sentinel;
        assert(neptun_mod::decode_settings(rec,gen,decoded)&&gen==generation&&same_settings(set,decoded));
    }
    assert(!neptun_mod::encode_settings(rec,0u,set));
    // Recompute checksum so generation zero is rejected independently of hash failure.
    neptun_mod::put_setting32(rec+4,0u);
    neptun_mod::put_setting32(rec+20,neptun_mod::setting_hash(rec));
    reject_unchanged();
    set.scale=5;assert(!neptun_mod::encode_settings(rec,2,set));
    assert(!neptun_mod::newer_settings(1u,1u)&&!neptun_mod::newer_settings(UINT32_MAX,UINT32_MAX));
    assert(neptun_mod::newer_settings(UINT32_MAX,UINT32_MAX-1u)&&!neptun_mod::newer_settings(UINT32_MAX-1u,UINT32_MAX));
    assert(neptun_mod::newer_settings(1,UINT32_MAX)&&!neptun_mod::newer_settings(UINT32_MAX,1));
    assert(neptun_mod::newer_settings(0x80000000u,1u)&&!neptun_mod::newer_settings(1u,0x80000000u));
    assert(!neptun_mod::newer_settings(0x80000001u,1u)&&!neptun_mod::newer_settings(1u,0x80000001u));
    assert(!neptun_mod::newer_settings(0x80000002u,1u)&&neptun_mod::newer_settings(1u,0x80000002u));
    std::printf("BT04A_SETTINGS_HOST_PASS single_bit_corruptions=%u rejected_outputs_unchanged=%u generation_roundtrips=%u\n",
                corruptions,corruptions+1u,unsigned(sizeof(generations)/sizeof(generations[0])));
    std::puts("BT04A_CAPTURE_WIRE_HOST_PASS");
}
