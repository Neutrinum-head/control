#include "iq_energy.hpp"
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <chrono>
using neptun::bt::EnergyWindow;
using neptun::bt::IQ8;
using neptun::bt::Quality;
int main() {
    EnergyWindow a,b;
    assert(a.read().quality==Quality::invalid);
    assert(!a.begin(0));
    const IQ8 x[]={{3,4},{-6,8},{0,0},{12,-5}};
    assert(a.begin(4));
    assert(a.append(x,2));
    assert(a.read().quality==Quality::incomplete);
    assert(a.append(x+2,2));
    auto m=a.read();
    assert(m.quality==Quality::valid && m.sum==294 && m.peak==169 && m.count==4);
    assert(b.begin(4) && b.append(x,4));
    auto v=b.read();
    assert(v.sum==m.sum && v.peak==m.peak && v.count==m.count && v.quality==m.quality);
    assert(!a.append(x,1) && a.read().quality==Quality::invalid);
    assert(a.begin(1) && !a.append(nullptr,1) && a.read().quality==Quality::invalid);
    assert(a.begin(4) && a.append(x,1));
    a.gap();
    assert(!a.append(x+1,3) && a.read().quality==Quality::invalid);
    const IQ8 edge[]={{-128,-128},{127,127},{-128,0},{0,0}};
    assert(a.begin(4) && a.append(edge,4));
    m=a.read();
    assert(m.quality==Quality::clipped && m.peak==32768 && m.sum==81410 && m.rail_count==3);
    const IQ8 zero[]={{0,0},{0,0}};
    assert(a.begin(2) && a.append(nullptr,0) && a.append(zero,2));
    m=a.read();
    assert(m.quality==Quality::valid && m.sum==0 && m.peak==0 && m.rail_count==0);
    // Generic synthetic energy contrast, not Bluetooth identification.
    IQ8 quiet[128], active[128];
    uint32_t rng=1234567u;
    for (unsigned k=0;k<128;++k) {
        rng=1664525u*rng+1013904223u;
        const int i=int((rng>>24)%7)-3;
        rng=1664525u*rng+1013904223u;
        const int q=int((rng>>24)%7)-3;
        quiet[k]={static_cast<int8_t>(i),static_cast<int8_t>(q)};
        active[k]={static_cast<int8_t>(i+40),static_cast<int8_t>(q-30)};
    }
    assert(a.begin(128) && a.append(quiet,128));
    assert(b.begin(128) && b.append(active,128));
    assert(a.read().quality==Quality::valid && b.read().quality==Quality::valid);
    assert(b.read().sum>100*a.read().sum);
    constexpr unsigned loops=100000;
    uint64_t checksum=0;
    const auto start=std::chrono::steady_clock::now();
    for (unsigned k=0;k<loops;++k) {
        assert(a.begin(128) && a.append((k&1)?quiet:active,128));
        checksum+=a.read().sum;
    }
    const auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
    assert(checksum>0);
    std::printf("BT02A_HOST_PASS samples=%u checksum=%llu seconds=%.6f host_only\n",loops*128,static_cast<unsigned long long>(checksum),elapsed);
}
