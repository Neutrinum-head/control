/*
 * NEPTUN HackRF A02-F1 MULTIBAND: portable scheduler and validated snapshots.
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Based on the Mayhem Spectrum sweep interface, not on its implementation.
 * Target: Mayhem nightly-tag-2026-11-04 (n_261104), HackRF Pro / PRALINE.
 */
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <limits>

namespace neptun_mb {

constexpr std::size_t kBandCount = 5;
constexpr std::size_t kSweepPoints = 320;
constexpr std::size_t kCachedPoints = 160; // Snapshot only: two sweep bins merged into one.
constexpr std::uint8_t kMaxRelativeDb = 40;
constexpr std::uint32_t kStaleAfterMs = 5000;
constexpr std::int16_t kNoData = std::numeric_limits<std::int16_t>::min();

struct BandDef {
    char label[8]; // Inline text avoids absolute cross-section pointers in PPMA.
    std::uint64_t start_hz;
    std::uint64_t stop_hz;
};

constexpr std::array<BandDef, kBandCount> kBandDefs{{
    {"B20", 832'000'000ULL, 862'000'000ULL},
    {"B8/900", 880'000'000ULL, 915'000'000ULL},
    {"B3/1800", 1'710'000'000ULL, 1'785'000'000ULL},
    {"B1/2100", 1'920'000'000ULL, 1'980'000'000ULL},
    {"B7/2600", 2'500'000'000ULL, 2'570'000'000ULL},
}};

enum class Validity : std::uint8_t { Unknown, Valid, Stale, Disabled };

struct BandSnapshot {
    std::array<std::uint8_t, kCachedPoints> level_above_floor_db{};
    std::int16_t noise_floor_cdbfs{0};
    std::uint32_t completed_at_ms{0};
    std::uint32_t scan_count{0};
    std::uint32_t dropped_count{0};
    bool has_complete{false};
    bool last_scan_ok{false};
};

class Scheduler {
   public:
    Scheduler() { reset(); }

    void reset() {
        for (auto& band : snapshots_) {
            band = BandSnapshot{};
            band.level_above_floor_db.fill(0);
        }
        enabled_.fill(true);
        current_ = 0;
        scanning_ = false;
        begin();
    }

    const BandSnapshot& snapshot(std::size_t i) const { return snapshots_[i]; }
    bool enabled(std::size_t i) const { return enabled_[i]; }
    std::size_t current_band() const { return current_; }
    bool scanning() const { return scanning_; }

    bool set_band_enabled(std::size_t i, bool value) {
        if (i >= kBandCount) return false;
        enabled_[i] = value;
        // Do not cancel an active sweep in flight; next selection skips it.
        return true;
    }

    void begin() {
        staging_.fill(kNoData);
        covered_.fill(0);
        covered_count_ = 0;
        scanning_ = true;
    }

    // Called only after Sweep::accept() returns non-null. The returned data
    // indexes are global display points, not a small slice-local buffer.
    bool ingest(const std::int16_t* src, std::uint16_t begin_x, std::uint16_t end_x) {
        if (!scanning_ || src == nullptr || begin_x > end_x || begin_x >= kSweepPoints) return false;
        const auto last = std::min<std::size_t>(end_x, kSweepPoints);
        for (std::size_t x = begin_x; x < last; ++x) {
            staging_[x] = src[x];
            if (!covered_[x]) {
                covered_[x] = 1;
                ++covered_count_;
            }
        }
        return true;
    }

    // Complete only after message.last AND Sweep::sweep_complete().
    // A failed pass never replaces the most recent valid spectrum.
    bool complete(bool engine_complete, std::uint32_t now_ms) {
        if (!scanning_) return false;
        auto& s = snapshots_[current_];
        const bool ok = engine_complete && (covered_count_ == kSweepPoints);
        ++s.scan_count;
        s.last_scan_ok = ok;
        if (ok) {
            // Approximate the 25th percentile with a 16-step binary search.
            // No 640-byte temporary buffer or std::nth_element in M0 stack.
            std::int32_t low = INT16_MIN;
            std::int32_t high = INT16_MAX;
            while (low < high) {
                const std::int32_t mid = low + (high - low) / 2;
                std::uint16_t count = 0;
                for (auto value : staging_)
                    if (value <= mid) ++count;
                if (count >= kSweepPoints / 4) high = mid;
                else low = mid + 1;
            }
            s.noise_floor_cdbfs = static_cast<std::int16_t>(low);
            // Keep all 320 RF samples for completeness, but cache only
            // 160 display peaks per band. This saves roughly 2.4 KiB RAM.
            for (std::size_t x = 0; x < kCachedPoints; ++x) {
                const std::size_t first = x * kSweepPoints / kCachedPoints;
                const std::size_t last = (x + 1) * kSweepPoints / kCachedPoints;
                std::int16_t peak = staging_[first];
                for (std::size_t j = first + 1; j < last; ++j)
                    peak = std::max(peak, staging_[j]);
                const std::int32_t delta_db =
                    std::clamp<std::int32_t>((std::int32_t(peak) - low) / 100, std::int32_t{0}, std::int32_t(kMaxRelativeDb));
                s.level_above_floor_db[x] = static_cast<std::uint8_t>(delta_db);
            }
            s.completed_at_ms = now_ms;
            s.has_complete = true;
        } else {
            ++s.dropped_count;
        }
        scanning_ = false;
        return ok;
    }

    // Call only after completing the current sweep; at least one band must
    // remain enabled. B20 may be disabled; the remaining four stay enabled.
    void advance() {
        for (std::size_t off = 1; off <= kBandCount; ++off) {
            const std::size_t candidate = (current_ + off) % kBandCount;
            if (enabled_[candidate]) {
                current_ = candidate;
                break;
            }
        }
        begin();
    }

    Validity validity(std::size_t i, std::uint32_t now_ms) const {
        if (!enabled_[i]) return Validity::Disabled;
        const auto& s = snapshots_[i];
        if (!s.has_complete) return Validity::Unknown;
        if (!s.last_scan_ok || static_cast<std::uint32_t>(now_ms - s.completed_at_ms) > kStaleAfterMs)
            return Validity::Stale;
        return Validity::Valid;
    }

    std::uint32_t age_ms(std::size_t i, std::uint32_t now_ms) const {
        const auto& s = snapshots_[i];
        return s.has_complete ? static_cast<std::uint32_t>(now_ms - s.completed_at_ms) : UINT32_MAX;
    }

   private:
    std::array<BandSnapshot, kBandCount> snapshots_{};
    std::array<bool, kBandCount> enabled_{{true, true, true, true, true}};
    std::array<std::int16_t, kSweepPoints> staging_{};
    std::array<std::uint8_t, kSweepPoints> covered_{};
    std::uint16_t covered_count_{0};
    std::size_t current_{0};
    bool scanning_{false};
};

static_assert(sizeof(Scheduler) < 2400, "Memory budget exceeded");
}  // namespace neptun_mb
