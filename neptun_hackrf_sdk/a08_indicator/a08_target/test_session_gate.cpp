// SPDX-License-Identifier: GPL-2.0-or-later
#include "session_gate.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_indicator::session_gate;
int main(){
    Gate g;
    constexpr uint8_t core=Image|Transport,all=core|Audio;
    assert(g.editable()&&!g.usable()&&!g.begin(0)&&!g.begin(Audio));
    assert(!g.begin(0x80)&&!g.close()&&!g.stop());
    assert(g.begin(all)&&g.epoch()==1&&!g.editable()&&!g.usable());
    assert(!g.observe({0,all,all,0,0}));
    assert(g.observe({1,Image,Image,0,0})&&!g.usable());
    assert(g.observe({1,all,all,0,0})&&g.usable());
    assert(!g.begin(core)&&!g.close());
    assert(g.stop()&&!g.usable()&&!g.editable());
    assert(g.observe({1,all,0,all,0})&&!g.close());
    assert(g.observe({1,all,0,all,core})&&!g.close());
    assert(g.observe({1,all,0,all,all})&&g.close());
    assert(g.editable()&&g.begin(core)&&g.epoch()==2);
    assert(!g.observe({1,all,0,all,all}));
    assert(g.observe({2,Image,0,0,0})&&g.stop());
    assert(!g.observe({2,Image,0,Image,core})&&g.state()==State::Fault);
    assert(!g.close()&&!g.begin(core));
    assert(g.observe({2,Image,0,core,core})&&g.close());
    assert(g.begin(core)&&g.epoch()==3);
    assert(!g.observe({3,Image,core,0,0})&&g.state()==State::Fault);
    assert(g.observe({3,0,0,core,core})&&g.close());
    assert(g.begin(core)&&g.observe({4,core,core,0,0}));
    assert(!g.observe({4,core,Image,0,0})&&g.state()==State::Fault);
    assert(!g.close()&&g.fault());
    assert(g.observe({4,core,0,core,core})&&g.close());
    for(unsigned i=0;i<1000;++i){
        assert(g.begin(all));
        const auto e=g.epoch();
        assert(g.observe({e,all,all,0,0}));
        assert(g.stop()&&g.observe({e,all,0,all,all})&&g.close());
        assert(!g.observe({e,all,all,0,0}));
    }
    std::puts("A08_SESSION_GATE_HOST_PASS 1000 cycles plus negative cases");
}
