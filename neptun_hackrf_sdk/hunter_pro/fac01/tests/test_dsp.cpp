// SPDX-License-Identifier: GPL-2.0-or-later
#include "p02_protocol.hpp"
#include <cassert>
#include <cstdio>
using namespace hunter_pro::p02;
static void burst_matrix(){
    Config c{};c.frame={97000000,fs_hz,1,512,1536};c.threshold_db=12;c.auto_learn=0;
    c.baseline_mode=2;c.baseline_floor=1e-8f;
    for(unsigned n:{8u,9u,64u,65u,128u,256u,512u}){
        Measurement m;assert(m.configure(c));
        EventPipe q;
        // Cross counter rollover without moving the storage or resetting losses.
        q.read=q.written=UINT32_MAX-31;
        std::array<float,fft_n> p{};p.fill(1e-8f);
        for(unsigned i=0;i<n;++i)p[512+2*i]=1e-2f;
        auto push=[](void* ctx,const hunter_pro::Event& e){
            Observation o{};o.bin=e.peak_bin;
            static_cast<EventPipe*>(ctx)->push(o);
        };
        const auto& r=m.process(p,1,push,&q);
        assert(r.event_count==n&&!r.omitted);
        unsigned received=0;
        Observation event{};
        while(q.pop(event)){assert(event.bin==512+2*received);++received;}
        assert(received==(n>64?64:n)&&received+q.lost==n);
    }
    puts("PASS DSP burst 8..512 peaks, FIFO wrap, order and loss accounting");
}
int main(){
    burst_matrix();
    Config c{};c.frame={97000000,fs_hz,1,1024,1025};c.threshold_db=12;c.auto_learn=0;
    Measurement m;assert(m.configure(c));
    std::array<float,fft_n> p{};p.fill(1e-8f);
    for(unsigned j=0;j<3;++j){assert(m.configure(c));assert(m.process(p,j).state==State::learning);}
    p[1024]=1e-2f;
    for(unsigned j=3;j<8;++j)assert(m.process(p,j).event_count==1);
    c.gain_epoch++;assert(m.configure(c));assert(m.process(p,8).state==State::learning);
    c.baseline_mode=2;c.baseline_floor=1e-8f;assert(m.configure(c));assert(m.process(p,9).event_count==1);
    assert(hunter_pro::rf_positive_khz(97018766)==97018);
    assert(hunter_pro::rf_positive_khz(7099999999LL)==7099999);
    puts("PASS local narrow temporal floor, independent baseline, gain epoch and RF bounds");
}
