// SPDX-License-Identifier: GPL-2.0-or-later
#include "profile_setup_wire.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace neptun_indicator;
namespace cfg=profile_setup;
int main(){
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
    assert(cfg::encode(packet,id,s,0,7000000000LL));
    channel::Settings decoded{};
    assert(cfg::decode(packet,id,decoded,0,7000000000LL));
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
    std::puts("A08_PROFILE_SETUP_WIRE_HOST_PASS");
}
