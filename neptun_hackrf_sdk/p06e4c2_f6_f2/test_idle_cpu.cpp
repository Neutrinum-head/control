#include "idle_cpu.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
struct Tcb {uint32_t p_prio,p_state;volatile uint32_t p_time;};
int main(){
    unsigned checks=0;
    Tcb idle{1,0,0}, other{64,1,0};
    auto sentinel=reinterpret_cast<Tcb*>(uintptr_t(1));
    Tcb* candidates[]={nullptr,&idle,&other,sentinel};
    for(auto current:candidates)for(auto tail:candidates)for(unsigned state=0;state<3;++state)
    for(unsigned prio=0;prio<3;++prio)for(uint32_t tick:{0u,1u,0x10000000u,0x10000001u,UINT32_MAX}){
        idle.p_state=state;idle.p_prio=prio;idle.p_time=tick;
        uint32_t value=0xdeadbeefu;
        bool valid=current&&tail&&((current==&idle)!=(tail==&idle))&&prio==1&&state==(current==&idle?1u:0u);
        assert(neptun_idle::sample(&idle,current,tail,1,1,0,value)==valid);++checks;
        assert(value==(valid?tick:0xdeadbeefu));++checks;
    }
    uint32_t v=0xdeadbeefu;
    assert(!neptun_idle::sample(static_cast<Tcb*>(nullptr),&other,&idle,1,1,0,v));++checks;
    assert(v==0xdeadbeefu);++checks;
    for(uint32_t busy=0;busy<=1000;++busy){
        for(uint32_t start:{0u,UINT32_MAX-500u,0x10000000u}){
            neptun_idle::CpuMeter m;
            assert(m.sample(start,start,v)&&v==0);++checks;
            assert(m.sample(start+1000u,start+1000u-busy,v)&&v==busy/10u);++checks;
        }
    }
    neptun_idle::CpuMeter m;
    assert(m.sample(0,0,v)&&v==0);++checks;
    v=0xdeadbeefu;
    assert(!m.sample(0,0,v)&&v==0xdeadbeefu);++checks;
    assert(!m.sample(1000,1001,v)&&v==0xdeadbeefu);++checks;
    assert(m.sample(2000,1501,v)&&v==50);++checks;
    assert(!m.sample(2000u+UINT32_MAX/100u+1u,1501,v));++checks;
    assert(m.sample(3000u+UINT32_MAX/100u+1u,2501,v)&&v==0);++checks;
    neptun_idle::CpuMeter wrap;
    assert(wrap.sample(UINT32_MAX-5u,UINT32_MAX-2u,v)&&v==0);++checks;
    assert(wrap.sample(4,3,v)&&v==40);++checks;
    std::printf("F6 IDLE CPU HOST PASS: %u checks\n",checks);
}
