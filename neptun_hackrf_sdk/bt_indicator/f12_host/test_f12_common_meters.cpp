#include "f12_target_bridge.hpp"
#include "f12_display_view.hpp"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <initializer_list>
using namespace neptun::f12;
int main(){
    native::Mailbox box{};target::CaptureSide p(box);target::DisplaySide c(box);
    assert(p.initialize(true));unsigned seq=0,cases=0,neg=0;
    for(bool native4:{false,true})for(unsigned trial=0;trial<512;++trial){
        ++seq;const unsigned n=native4?2034:398;
        c.invalidate();assert(p.begin(seq,true));assert(p.observe(seq,native4,true));
        long double sum=0,sum2=0;uint32_t w=0,w2=0;unsigned used=0;
        for(unsigned i=0;i<n;++i){const uint16_t a=uint16_t((i*trial+trial*17u)%2897u);p.observer().sample(a);sum+=a;sum2+=static_cast<long double>(a)*a;w+=a;w2+=uint32_t(a)*a;++used;
            if(used==127||i+1==n){p.observer().window(used,w,w2);used=w=w2=0;}}
        assert(p.finish(seq,false,n,true)&&c.accept(seq,native4,n,true));
        const auto* f=c.read(seq);assert(f&&f==c.read(seq));
        const long double mean=sum/n;assert(f->components.dc_q8==std::llround(mean*mean));
        assert(f->components.ac_q8==std::llround(sum2/n-mean*mean));
        display::ScopeView v{};v.update(&f->scope);assert(v.bins==64);assert(!f->scope.timing.width_valid());
        assert(!c.read(seq-1));++cases;
        if(trial%16==0){++seq;c.invalidate();assert(p.begin(seq,true)&&p.no_data(seq,true)&&c.absent(seq,true));assert(!c.read(seq)&&!c.read(seq-1));++neg;}
    }
    assert(p.close(true));std::printf("COMMON_METERS_PASS cases=%u gap_checks=%u\n",cases,neg);
}
