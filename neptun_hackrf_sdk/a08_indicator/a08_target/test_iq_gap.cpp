#include "iq_gap.hpp"
#include <cassert>
using neptun_indicator::iq_gap::Run;
int main(){
    Run r{};
    r.accept(UINT32_MAX-13u); assert(r.max_tagged==0 && r.seen);
    r.accept(16); assert(r.max_tagged==31); // wrap, exactly 30 ms
    r.accept(47); assert(r.max_tagged==32); // 31 ms, not rounded to 30
    r.seen=false;
    r.accept(1000000); assert(r.max_tagged==32); // intentionally disabled period
    r.accept(1000001); assert(r.max_tagged==32);
    r.accept(1090000); assert(r.max_tagged==65535);
    r={};assert(!r.max_tagged && !r.seen);
    r.accept(3);r.accept(3);assert(r.max_tagged==1); // distinct sources, same tick
    static_assert(sizeof(Run)==8);
}
