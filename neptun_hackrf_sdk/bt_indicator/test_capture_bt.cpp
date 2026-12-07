#include "capture_bt.hpp"
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "bt_wire.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
using namespace neptun::bt;
int main(){
    IQ8 data[raw_samples]{};
    BleSync workspace;
    auto measure=[&](){return capture_level(workspace,[&](unsigned n){return data[n];});};
    auto r=measure();assert(!r.hits&&!r.clipped&&!r.rf_peak);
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
    data[0]={127,0};r=measure();assert(r.clipped&&!r.hits&&!r.rf_peak);
    data[0]=saved;r=measure();assert(r.hits==first.hits&&r.sum==first.sum&&r.peak==first.peak);
    // Low amplitude test, same known synthetic lab waveform.
    for(auto& x:data){x.i=static_cast<int8_t>(std::lround(x.i/10.0));x.q=static_cast<int8_t>(std::lround(x.q/10.0));}
    r=measure();assert(r.hits==1&&!r.clipped&&r.sum>0&&r.sum<first.sum&&r.rf_peak>0&&r.rf_peak<first.rf_peak);
    for(auto& x:data)x={0,0};
    r=measure();assert(!r.hits&&!r.clipped);
    // Unmodulated in-band energy is visible but is not a BLE sync.
    for(auto& x:data)x={40,0};
    r=measure();assert(!r.hits&&!r.clipped&&r.rf_peak>=1500u&&r.rf_peak<=1700u);
    uint8_t buf[512]{};
    neptun_bt_wire::Result out{};
    assert(!neptun_bt_wire::read(buf,1,out));
    assert(neptun_bt_wire::publish(buf,{1,1,560000,560000,false,3600}));
    assert(neptun_bt_wire::read(buf,1,out)&&out.sum==560000&&out.hits==1&&out.rf_peak==3600);
    assert(!neptun_bt_wire::read(buf,2,out));
    buf[neptun_bt_wire::offset+12]^=1;
    assert(!neptun_bt_wire::read(buf,1,out));
    assert(!neptun_bt_wire::publish(buf,{2,0,1,0,false}));
    assert(!neptun_bt_wire::publish(buf,{2,0,0,0,true,1}));
    assert(neptun_bt_wire::publish(buf,{2,0,0,0,false,1600}));
    assert(neptun_bt_wire::read(buf,2,out)&&out.rf_peak==1600&&!out.hits);
    buf[neptun_bt_wire::offset+21]^=1;
    assert(!neptun_bt_wire::read(buf,2,out));
    assert(neptun_bt_wire::publish(buf,{2,0,0,0,true}));
    assert(neptun_bt_wire::read(buf,2,out)&&out.clipped);
    std::puts("BT04A_CAPTURE_WIRE_HOST_PASS");
}
