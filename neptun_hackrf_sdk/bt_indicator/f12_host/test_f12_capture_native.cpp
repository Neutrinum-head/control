#include "capture_bt.hpp"
#ifdef F12_CANDIDATE
#include "f12_capture_observer.hpp"
#include "f12_ipc_payload.hpp"
#include "f12_native_codec.hpp"
#endif
#include <array>
#include <cassert>
#include <cstdio>
#include <random>
using namespace neptun::bt;
static unsigned count_reads=0;
static void print_measurement(const CaptureLevel& m,const neptun_mod::View& v){
    std::printf("%u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u",m.hits,m.sum,m.peak,unsigned(m.clipped),m.rf_peak,m.avg_q8,m.act_q8,m.valid_samples,m.power_sum,m.rail_pairs,v.cv2,v.kurt,v.r1sq,v.count,v.rails,v.zoom);
    for(unsigned j=0;j<neptun_mod::slots;++j)std::printf(" %u %u",v.iq[j],v.phase[j]);
    std::printf(" %u\n",count_reads);
}
#ifdef F12_CANDIDATE
// Independent full-tap FIR, no changes to the tested receive implementation.
static uint16_t env_reference(const std::array<IQ8,raw_samples>& data,bool native,unsigned pos){
    int32_t i=0,q=0;
    constexpr int16_t taps15[]={110,-154,-202,1138,-852,-3041,9172,20426,9172,-3041,-852,1138,-202,-154,110};
    for(unsigned k=0;k<(native?15u:taps);++k){const int c=native?taps15[k]:fir[k];i+=c*data[pos-k].i;q+=c*data[pos-k].q;}
    i=round_q15(i);q=round_q15(q);assert(i>-128&&i<127&&q>-128&&q<127);return uint16_t(envelope_q4(uint32_t(i*i+q*q)));
}
#endif
int main(){
    std::mt19937 rng(59012);std::array<IQ8,raw_samples> data{};unsigned trials=0;
#ifdef F12_CANDIDATE
    neptun::f12::CaptureObserver obs;neptun::f12::native::Mailbox mailbox{};neptun::f12::native::Producer producer(mailbox);neptun::f12::native::Consumer consumer(mailbox);assert(producer.initialize(true));const neptun::f12::Context ctx{1,4000000,100,300,10};unsigned good=0,rejected=0;
#endif
    for(bool native:{false,true})for(unsigned mode=0;mode<5;++mode)for(unsigned trial=0;trial<100;++trial){
        ++trials;
        for(unsigned n=0;n<raw_samples;++n){
            if(trial==0)data[n]={0,0};
            else if(trial==1)data[n]={40,0};
            else if(trial==2)data[n]={int8_t((n%40<10)?60:0),0};
            else data[n]={int8_t(int(rng()%201)-100),int8_t(int(rng()%201)-100)};
        }
        if(trial%17==3)data[trial]={127,0};
        BleSync detector;neptun_mod::Accumulator mod;mod.reset();count_reads=0;
        const auto sample=[&](unsigned pos){++count_reads;assert(pos<raw_samples);return data[pos];};
#ifdef F12_CANDIDATE
        assert(producer.begin(trials,ctx.epoch,true));
        assert(obs.begin(trials,ctx,native));
        const auto m=native?capture_level_fpga(detector,sample,&mod,mode,&obs):capture_level(detector,sample,&mod,mode,&obs);
        neptun::f12::Features f{};const bool ok=obs.finish({trials,1,true,true,true,true},m.clipped,m.valid_samples);
        assert(ok==!m.clipped);
        if(ok){++good;assert(obs.read(trials,1,f));neptun::f12::FeatureTransaction ref;assert(ref.begin({trials,ctx,0,uint16_t(m.valid_samples)},false));
            for(unsigned n=native?14u:taps-1;n<raw_samples;n+=native?1u:5u)assert(ref.push(env_reference(data,native,n)));
            assert(ref.finish({trials,1,true,true,true,true}));neptun::f12::Features expected{};assert(ref.read(trials,1,expected));
            assert(f.components.dc_q8==expected.components.dc_q8&&f.components.ac_q8==expected.components.ac_q8);
            for(unsigned j=0;j<f.scope.bins;++j)assert(f.scope.trace[j].lo==expected.scope.trace[j].lo&&f.scope.trace[j].hi==expected.scope.trace[j].hi);
            assert(f.scope.timing.width_sum==expected.scope.timing.width_sum&&f.scope.timing.period_sum==expected.scope.timing.period_sum);
            neptun::f12::native::Frame frame{};
            assert(neptun::f12::native::make_frame(f,frame)&&producer.publish(frame,true));
            neptun::f12::Features received{};
            assert(consumer.collect(trials,ctx.epoch,true,[&](const auto& wire){return neptun::f12::native::decode_frame(wire,trials,ctx,m.valid_samples,received);}));
            neptun::f12::native::Frame reencoded{};assert(neptun::f12::native::make_frame(received,reencoded));
            for(unsigned j=0;j<sizeof frame.payload;++j)assert(frame.payload[j]==reencoded.payload[j]);
            for(unsigned j=0;j<sizeof frame.descriptor;++j)assert(frame.descriptor[j]==reencoded.descriptor[j]);
            assert(neptun::f12::native::acknowledged(mailbox,trials));
        }else{++rejected;assert(!obs.read(trials,1,f));assert(producer.discard(true));assert(mailbox.frame.descriptor[0]==0&&mailbox.ack_sequence==0);}

#else
        const auto m=native?capture_level_fpga(detector,sample,&mod,mode):capture_level(detector,sample,&mod,mode);
#endif
        neptun_mod::View v{};if(!m.clipped)mod.finish(v);v.rails=m.rail_pairs;print_measurement(m,v);
    }
#ifdef F12_CANDIDATE
    assert(producer.close(true));
    std::fprintf(stderr,"F12_CAPTURE_NATIVE_MAILBOX_PASS cases=%u valid=%u rejected=%u observer=%zu\n",trials,good,rejected,sizeof(neptun::f12::CaptureObserver));
#else
    std::fprintf(stderr,"F12_BASELINE_REFERENCE_PASS cases=%u\n",trials);
#endif
}
