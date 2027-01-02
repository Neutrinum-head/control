// SPDX-License-Identifier: GPL-2.0-or-later
// Isolated diagnostic only; production trace_tools.hpp remains unchanged.
#include "../neptun_core/trace_tools.hpp"
#include <cstdint>
static_assert(sizeof(unsigned)==4, "32-bit coordinate diagnostic");
namespace core01b {
template<class Run>
inline bool candidate(unsigned x0,unsigned y0,unsigned x1,unsigned y1,Run run) {
    if(x1<x0)return false;
    if(x0==x1) {
        run(x0,y0<y1?y0:y1,y0<y1?y1:y0);
        return true;
    }
    const unsigned dx=x1-x0;
    const bool rising=y1>=y0;
    const unsigned dy=rising?y1-y0:y0-y1;
    const unsigned q=dy/dx;
    const unsigned rem=dy%dx;
    const unsigned threshold=dx-rem;
    unsigned error=0,y=y0;
    run(x0,y,y);
    for(unsigned x=x0;x!=x1;) {
        ++x;
        unsigned move=q;
        if(error>=threshold) {
            error-=threshold;
            ++move;
        } else {
            error+=rem;
        }
        const unsigned previous=y;
        y=rising?y+move:y-move;
        run(x,y<previous?y:previous,y<previous?previous:y);
    }
    return true;
}
}
#if defined(HOST_TEST)
#include <array>
#include <cassert>
#include <cstdio>
#include <limits>
struct Run { unsigned x,lo,hi; };
int main() {
    std::array<Run,257> expected{};
    uint64_t cases=0,runs=0;
    const auto check=[&](unsigned x0,unsigned y0,unsigned x1,unsigned y1) {
        size_t count=0,actual=0;
        const bool a=neptun_core::raster_line(x0,y0,x1,y1,
            [&](unsigned x,unsigned lo,unsigned hi) {
                assert(count<expected.size());
                expected[count++]={x,lo,hi};
            });
        const bool b=core01b::candidate(x0,y0,x1,y1,
            [&](unsigned x,unsigned lo,unsigned hi) {
                assert(actual<count);
                const auto& e=expected[actual++];
                assert(e.x==x&&e.lo==lo&&e.hi==hi);
            });
        assert(a==b&&count==actual);
        ++cases;runs+=count;
    };
    constexpr unsigned max=std::numeric_limits<unsigned>::max();
    for(unsigned dx=0;dx<=204;++dx) {
        for(unsigned dy=0;dy<=207;++dy) {
            check(0,0,dx,dy);
            check(0,dy,dx,0);
            check(max-dx,max-dy,max,max);
            check(max-dx,max,max,max-dy);
        }
    }
    for(unsigned dx=0;dx<=256;++dx) {
        check(0,0,dx,max);
        check(max-dx,max,max,0);
        check(0,1,dx,max-1);
        check(max-dx,max-1,max,1);
    }
    uint32_t state=0x12876abdu;
    for(unsigned i=0;i<8192;++i) {
        state=state*1664525u+1013904223u;
        const unsigned dx=state%257u;
        state=state*1664525u+1013904223u;
        const unsigned y0=state;
        state=state*1664525u+1013904223u;
        const unsigned y1=state;
        check(max-dx,y0,max,y1);
    }
    check(7,0,6,max);
    std::printf("CORE01B_HOST_DIFFERENTIAL_PASS cases=%llu runs=%llu\n",
        static_cast<unsigned long long>(cases),static_cast<unsigned long long>(runs));
}
#elif defined(REFERENCE) || defined(CANDIDATE)
// Caller provides space for two unsigned values per inclusive x-coordinate.
// This probe is a compile-only object, not an exported production API.
bool core01b_probe(unsigned x0,unsigned y0,unsigned x1,unsigned y1,unsigned* out) {
    const auto sink=[&](unsigned x,unsigned lo,unsigned hi) {
        const size_t index=size_t(x-x0)*2;
        out[index]=lo;out[index+1]=hi;
    };
#if defined(REFERENCE)
    return neptun_core::raster_line(x0,y0,x1,y1,sink);
#else
    return core01b::candidate(x0,y0,x1,y1,sink);
#endif
}
#else
#error Select HOST_TEST, REFERENCE or CANDIDATE
#endif
