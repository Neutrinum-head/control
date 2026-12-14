#include "capture_bt.hpp"
#include "f12_target_bridge.hpp"
#include <array>
#include <cassert>
#include <cstdio>
#include <random>
using namespace neptun::bt;
using namespace neptun::f12;
using namespace neptun::f12::target;
static unsigned read_count=0;
static void print_measurement(const CaptureLevel& m,const neptun_mod::View& v){
    std::printf("%u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u",m.hits,m.sum,m.peak,unsigned(m.clipped),m.rf_peak,m.avg_q8,m.act_q8,m.valid_samples,m.power_sum,m.rail_pairs,v.cv2,v.kurt,v.r1sq,v.count,v.rails,v.zoom);
    for(unsigned j=0;j<neptun_mod::slots;++j)std::printf(" %u %u",v.iq[j],v.phase[j]);
    std::printf(" %u\n",read_count);
}
static void feed(CaptureSide& p,uint32_t seq,bool native4){
    assert(p.observe(seq,native4,true));
    const unsigned n=native4?2034:398;
    for(unsigned k=0;k<n;++k)p.observer().sample(640);
    p.observer().window(n,n*640u,n*640u*640u);
}
static unsigned negative_cases(){
    unsigned n=0;
    {native::Mailbox m{};CaptureSide p(m);assert(!p.initialize(false));assert(!p.begin(1,true));++n;}
    {native::Mailbox m{};CaptureSide p(m);assert(p.initialize(true));assert(!p.begin(1,false));assert(!p.begin(2,true));++n;}
    {native::Mailbox m{};CaptureSide p(m);assert(p.initialize(true)&&p.begin(1,true));assert(!p.observe(1,false,false));assert(!p.no_data(1,true));++n;}
    {native::Mailbox m{};CaptureSide p(m);assert(p.initialize(true)&&p.begin(1,true));assert(!p.observe(2,false,true));++n;}
    {native::Mailbox m{};CaptureSide p(m);assert(p.initialize(true)&&p.begin(1,true));feed(p,1,false);assert(!p.finish(1,false,2034,true));++n;}
    {native::Mailbox m{};CaptureSide p(m);assert(p.initialize(true)&&p.begin(1,true));feed(p,1,false);assert(!p.finish(1,false,398,false));++n;}
    {native::Mailbox m{};CaptureSide p(m);assert(p.initialize(true)&&p.begin(1,true));feed(p,1,false);assert(!p.finish(1,true,398,true));++n;}
    {native::Mailbox m{};CaptureSide p(m);assert(p.initialize(true)&&p.begin(1,true));feed(p,1,false);assert(p.finish(1,false,398,true));assert(!p.begin(2,true));assert(m.frame.descriptor[0]=='F');++n;}
    {native::Mailbox m{};CaptureSide p(m);DisplaySide c(m);assert(p.initialize(true)&&p.begin(1,true));feed(p,1,false);assert(p.finish(1,false,398,true));assert(!c.accept(1,false,398,false));assert(!m.ack_sequence&&!c.read(1));++n;}
    {native::Mailbox m{};CaptureSide p(m);DisplaySide c(m);assert(p.initialize(true)&&p.begin(1,true));feed(p,1,false);assert(p.finish(1,false,398,true));assert(!c.absent(1,true));assert(!m.ack_sequence);++n;}
    {native::Mailbox m{};CaptureSide p(m);DisplaySide c(m);assert(p.initialize(true)&&p.begin(1,true));feed(p,1,false);assert(p.finish(1,false,398,true));m.frame.payload[100]^=1;assert(!c.accept(1,false,398,true));assert(!m.ack_sequence&&!c.read(1));++n;}
    {native::Mailbox m{};CaptureSide p(m);DisplaySide c(m);assert(p.initialize(true)&&p.begin(1,true));feed(p,1,false);assert(p.finish(1,false,398,true));assert(!c.accept(1,true,2034,true));assert(!m.ack_sequence);++n;}
    {native::Mailbox m{};CaptureSide p(m);DisplaySide c(m);assert(p.initialize(true)&&p.begin(1,true));assert(p.no_data(1,true)&&c.absent(1,true));assert(!c.absent(1,true));++n;}
    {native::Mailbox m{};CaptureSide p(m);DisplaySide c(m);assert(p.initialize(true)&&p.begin(1,true));feed(p,1,false);assert(p.finish(1,false,398,true)&&c.accept(1,false,398,true));assert(c.read(1)&&!c.read(2));c.invalidate();assert(!c.read(1));assert(!c.accept(1,false,398,true));++n;}
    {native::Mailbox m{};CaptureSide p(m);assert(p.initialize(true)&&p.begin(1,true));feed(p,1,false);assert(p.finish(1,false,398,true));assert(!p.close(true));assert(m.frame.descriptor[0]=='F');++n;}
    {native::Mailbox m{};CaptureSide p(m);assert(p.initialize(true)&&p.begin(1,true));p.fault();assert(!p.close(true));++n;}
    return n;
}
int main(){
    native::Mailbox mbox{};CaptureSide producer(mbox);DisplaySide consumer(mbox);assert(producer.initialize(true));
    std::mt19937 rng(59012);std::array<IQ8,raw_samples> data{};unsigned seq=0,good=0,clip=0,gaps=0,cases=0;
    for(bool native4:{false,true})for(unsigned mode=0;mode<5;++mode)for(unsigned trial=0;trial<100;++trial){
        if(trial%11==0){++seq;++gaps;consumer.invalidate();assert(producer.begin(seq,true)&&producer.no_data(seq,true)&&consumer.absent(seq,true));assert(!consumer.read(seq));}
        ++seq;++cases;
        for(unsigned n=0;n<raw_samples;++n){
            if(trial==0)data[n]={0,0};
            else if(trial==1)data[n]={40,0};
            else if(trial==2)data[n]={int8_t((n%40<10)?60:0),0};
            else data[n]={int8_t(int(rng()%201)-100),int8_t(int(rng()%201)-100)};
        }
        if(trial%17==3)data[trial]={127,0};
        BleSync detector;neptun_mod::Accumulator mod;mod.reset();read_count=0;consumer.invalidate();
        auto sample=[&](unsigned i){++read_count;assert(i<raw_samples);return data[i];};
        assert(producer.begin(seq,true)&&producer.observe(seq,native4,true));
        const auto result=native4?capture_level_fpga(detector,sample,&mod,mode,&producer.observer()):capture_level(detector,sample,&mod,mode,&producer.observer());
        assert(producer.finish(seq,result.clipped,result.valid_samples,true));
        if(result.clipped){++clip;assert(consumer.absent(seq,true));assert(!consumer.read(seq));}
        else {++good;assert(consumer.accept(seq,native4,result.valid_samples,true));const auto* f=consumer.read(seq);assert(f&&f->scope.count==result.valid_samples&&f->scope.context.epoch==seq&&f->scope.context.same(context(seq)));assert(!f->scope.timing.widths&&!f->scope.timing.periods);assert(native::acknowledged(mbox,seq));assert(!consumer.read(seq-1));}
        neptun_mod::View v{};if(!result.clipped)mod.finish(v);v.rails=result.rail_pairs;print_measurement(result,v);
    }
    assert(producer.close(true));assert(good==868&&clip==132&&cases==1000&&gaps==100);
    const unsigned negatives=negative_cases();assert(negatives==16);
    std::fprintf(stderr,"TARGET_BRIDGE_HOST_PASS cases=%u valid=%u clipped=%u gaps=%u negative=%u capture_host=%zu display_host=%zu mailbox=%zu\n",cases,good,clip,gaps,negatives,sizeof(CaptureSide),sizeof(DisplaySide),sizeof(mbox));
}
