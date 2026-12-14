#include "f12_event_lifecycle.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun::f12::events;
int main(){
    unsigned sessions=0, rejected=0, completions=0;
    Lifecycle g; Ticket old{};
    for(unsigned k=0;k<4096;++k){
        assert(g.open());++sessions;
        Ticket t{};assert(g.reserve(t));
        Ticket unused{};assert(!g.reserve(unused));++rejected;
        assert(!g.dispatch(old));++rejected;
        if(k%4==0){assert(g.transport_failed(t));assert(!g.dispatch(t));++rejected;assert(g.reserve(t));}
        if(k%4==1){assert(g.stop());assert(!g.dispatch(t));++rejected;}
        else {
            assert(g.dispatch(t));assert(!g.dispatch(t));++rejected;
            if(k%4==2){assert(g.stop());assert(g.state()==State::Draining);assert(!g.destroy_allowed(true,true));++rejected;}
            assert(g.complete(t,true));++completions;
            assert(!g.complete(t,true));++rejected;
            assert(g.stop());
        }
        assert(!g.destroy_allowed(false,true));assert(!g.destroy_allowed(true,false));rejected+=2;
        assert(g.destroy_allowed(true,true));old=t;
    }
    Lifecycle f;Ticket t{};assert(f.open()&&f.reserve(t)&&f.dispatch(t));assert(!f.complete(t,false));assert(f.state()==State::Fault);assert(!f.open()&&!f.stop()&&!f.destroy_allowed(true,true));rejected+=4;
    printf("EVENT_LIFECYCLE_PASS sessions=%u completions=%u rejected=%u sizeof=%zu\n",sessions,completions,rejected,sizeof(Lifecycle));
}
