// SPDX-License-Identifier: GPL-2.0-or-later
#include "event_metadata.hpp"
#include <cassert>
#include <iostream>
#include <limits>
using namespace neptun_hunter;
int main() {
    constexpr Context active{7, 19, 3};
    const Observation base{active, {6000000000ULL, 7100000000ULL, true},
                           100, 6500000000ULL, -42000,
                           Unit::Dbfs, Calibration::Uncalibrated, Quality::Complete};
    assert(freshness(base, active, 100, 0) == Freshness::Current);
    assert(freshness(base, active, 110, 10) == Freshness::Current);
    assert(freshness(base, active, 111, 10) == Freshness::Stale);
    assert(freshness(base, active, 99, 10) == Freshness::Invalid);
    assert(freshness(base, {8, 19, 3}, 110, 10) == Freshness::Incompatible);
    assert(freshness(base, {7, 20, 3}, 110, 10) == Freshness::Incompatible);
    assert(freshness(base, {7, 19, 4}, 110, 10) == Freshness::Incompatible);
    assert(freshness(base, {0, 19, 3}, 110, 10) == Freshness::Invalid);
    auto o = base;
    o.approximate_hz = o.coverage.lo_hz;
    assert(freshness(o, active, 110, 10) == Freshness::Current);
    o.approximate_hz = o.coverage.hi_hz;
    assert(freshness(o, active, 110, 10) == Freshness::Invalid);
    o = base; o.coverage.qualified = false;
    assert(freshness(o, active, 110, 10) == Freshness::Invalid);
    o = base; o.coverage.hi_hz = o.coverage.lo_hz;
    assert(freshness(o, active, 110, 10) == Freshness::Invalid);
    for (Quality q : {Quality::NoData, Quality::Overload, Quality::Fault, Quality(255)}) {
        o = base; o.quality = q;
        assert(freshness(o, active, 110, 10) == Freshness::Invalid);
    }
    o = base; o.unit = Unit::Dbm;
    assert(freshness(o, active, 110, 10) == Freshness::Invalid);
    o.calibration = Calibration::Qualified;
    assert(freshness(o, active, 110, 10) == Freshness::Current);
    o.unit = Unit(255);
    assert(freshness(o, active, 110, 10) == Freshness::Invalid);
    o = base; o.calibration = Calibration(255);
    assert(freshness(o, active, 110, 10) == Freshness::Invalid);
    o = base; o.context.profile_revision = 0;
    assert(freshness(o, active, 110, 10) == Freshness::Invalid);
    o = base; o.capture_tick = std::numeric_limits<uint64_t>::max() - 1;
    assert(freshness(o, active, std::numeric_limits<uint64_t>::max(), 1) == Freshness::Current);
    assert(freshness(o, active, 0, 1) == Freshness::Invalid);
    std::cout << "HUNTER_EVENT_METADATA_HOST_PASS sizeof(Observation)="
              << sizeof(Observation) << "\n";
}
