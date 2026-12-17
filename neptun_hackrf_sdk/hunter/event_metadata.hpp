// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

namespace neptun_hunter {
// Host-only logical metadata; NOT a packed IPC or persistence ABI.
// All intervals are half-open. Clock ticks are monotonic within an epoch.
enum class Unit : uint8_t { Dbfs, Dbm };
enum class Calibration : uint8_t { Uncalibrated, Qualified };
enum class Quality : uint8_t { Complete, NoData, Overload, Fault };
enum class Freshness : uint8_t { Invalid, Incompatible, Stale, Current };
struct Context {
    uint64_t epoch;
    uint64_t profile_revision;
    uint32_t configuration_generation;
};
struct Coverage {
    uint64_t lo_hz;
    uint64_t hi_hz;
    bool qualified;
};
struct Observation {
    Context context;
    Coverage coverage;
    uint64_t capture_tick;
    uint64_t approximate_hz;
    int32_t level_millidb;
    Unit unit;
    Calibration calibration;
    Quality quality;
};
constexpr bool valid_context(Context c) {
    return c.epoch != 0 && c.profile_revision != 0 &&
           c.configuration_generation != 0;
}
constexpr bool same_context(Context a, Context b) {
    return a.epoch == b.epoch && a.profile_revision == b.profile_revision &&
           a.configuration_generation == b.configuration_generation;
}
constexpr bool valid_level(Unit u, Calibration c) {
    return (u == Unit::Dbfs || u == Unit::Dbm) &&
           (c == Calibration::Uncalibrated || c == Calibration::Qualified) &&
           (u != Unit::Dbm || c == Calibration::Qualified);
}
constexpr bool contains(Coverage c, uint64_t hz) {
    return c.qualified && c.lo_hz < c.hi_hz &&
           hz >= c.lo_hz && hz < c.hi_hz;
}
constexpr Freshness freshness(const Observation& o, Context active,
                              uint64_t now_tick, uint64_t max_age_ticks) {
    if (!valid_context(o.context) || !valid_context(active) ||
        o.quality != Quality::Complete ||
        !contains(o.coverage, o.approximate_hz) ||
        !valid_level(o.unit, o.calibration))
        return Freshness::Invalid;
    if (!same_context(o.context, active))
        return Freshness::Incompatible;
    if (o.capture_tick > now_tick)
        return Freshness::Invalid;
    return now_tick - o.capture_tick > max_age_ticks
        ? Freshness::Stale : Freshness::Current;
}
} // namespace neptun_hunter
