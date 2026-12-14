#include "ble_sync.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
using namespace neptun::bt;
static constexpr uint64_t sync=(UINT64_C(0x8E89BED6)<<8)|0xAA;
static std::vector<IQ8> signal(uint64_t word,unsigned offset,int amp,bool clip=false) {
    std::vector<IQ8> v;
    double phase=0;
    auto emit=[&](bool bit){
        phase+=(bit?1:-1)*0.392699081698724;
        v.push_back({static_cast<int8_t>(std::lround(amp*std::cos(phase))),
                     static_cast<int8_t>(std::lround(amp*std::sin(phase)))});
    };
    for(unsigned i=0;i<offset+4;++i)emit(false);
    for(unsigned bit=0;bit<40;++bit)
        for(unsigned k=0;k<4;++k)emit((word>>bit)&1u);
    for(unsigned i=0;i<8;++i)emit(false);
    if(clip)v[offset+70]={127,0};
    return v;
}
static unsigned count(BleSync& d,const std::vector<IQ8>& v,SelectiveLevel& level){
    unsigned n=0;SyncLevel e{};
    for(auto x:v)if(d.push(x,e)){assert(level.add(e));++n;}
    return n;
}
int main(){
    BleSync d;SelectiveLevel level;SyncLevel e{};
    assert(!d.configure(2000000,100));
    assert(!d.push({30,30},e));
    assert(!d.configure(4000000,0));
    assert(d.configure(4000000,100));
    for(unsigned offset=0;offset<4;++offset){
        d.gap();level.reset();
        assert(count(d,signal(sync,offset,60),level)==1);
        const auto m=level.take();
        assert(m.valid&&m.observations==1&&m.sum>550000&&m.sum<600000);
        assert(m.peak_sync_sum==m.sum);
        assert(!level.take().valid);
    }
    d.gap();assert(count(d,signal(sync^UINT64_C(0x10000),0,60),level)==0);
    d.gap();assert(count(d,signal(0,0,60),level)==0);
    d.gap();assert(count(d,signal(sync,0,2),level)==0);
    d.gap();assert(count(d,signal(sync,0,60,true),level)==0);
    d.gap();
    auto v=signal(sync,0,60);
    for(unsigned i=0;i<80;++i)assert(!d.push(v[i],e));
    d.gap();
    for(unsigned i=80;i<v.size();++i)assert(!d.push(v[i],e));
    d.gap();
    uint32_t r=12345;
    for(unsigned i=0;i<100000;++i){
        r=r*1664525u+1013904223u;
        const int8_t x=int8_t(int((r>>24)%121)-60);
        r=r*1664525u+1013904223u;
        const int8_t y=int8_t(int((r>>24)%121)-60);
        assert(!d.push({x,y},e));
    }
    level.reset();assert(level.add({16000,160}));assert(level.add({32000,160}));
    auto s=level.take();assert(s.valid&&s.sum==48000&&s.observations==2&&s.peak_sync_sum==32000);
    assert(!level.add({1,0}));assert(!level.take().valid);
    level.reset();assert(level.add({16000,160}));level.invalidate();assert(!level.take().valid);
    std::printf("BT03A_HOST_PASS synthetic only; detector state=%zu bytes\n",sizeof(BleSync));
}
