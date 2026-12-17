// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../hunter/event_metadata.hpp"
#include "../spectrum_module/spectrum_module.hpp"
#include <cstddef>
#include <cstdint>

namespace neptun_hunter {
// Offline application model, not a target wire format or RF driver.
struct SettingsKey {
    uint64_t profile_revision;
    uint64_t rf_settings_revision;
};
constexpr bool valid_key(SettingsKey k) {
    return k.profile_revision != 0 && k.rf_settings_revision != 0;
}
constexpr bool same_key(SettingsKey a, SettingsKey b) {
    return a.profile_revision == b.profile_revision &&
           a.rf_settings_revision == b.rf_settings_revision;
}
// Presence is supplied by a qualified measurement adapter, not inferred here.
struct Sample {
    Observation observation;
    SettingsKey settings;
    bool present;
};
constexpr bool current_sample(const Sample& s, Context active, SettingsKey key,
                              uint64_t now, uint64_t max_age) {
    return valid_key(key) && same_key(s.settings, key) &&
           key.profile_revision == active.profile_revision &&
           freshness(s.observation, active, now, max_age) == Freshness::Current;
}
constexpr bool same_region(Coverage a, Coverage b) {
    return a.qualified && b.qualified && a.lo_hz == b.lo_hz && a.hi_hz == b.hi_hz;
}
enum class Change : uint8_t {
    Unknown, Incompatible, NotObserved, Quiet, Known, New, Changed, Inactive
};
class Reference {
public:
    // Non-owning, exclusive caller storage; source must not overlap storage.
    Reference(Sample* storage, size_t capacity) : storage_(storage), capacity_(capacity) {}
    Reference(const Reference&) = delete;
    Reference& operator=(const Reference&) = delete;
    // Explicit operator commit; failed validation preserves previous reference.
    bool commit(const Sample* input, size_t count, Context active,
                SettingsKey key, uint64_t now, uint64_t max_age,
                uint64_t revision) {
        if (!storage_ || !input || !count || count > capacity_ ||
            !revision || revision <= revision_ || !valid_key(key)) return false;
        for (size_t i=0; i<count; ++i) {
            if (!current_sample(input[i], active, key, now, max_age)) return false;
            if (i && input[i-1].observation.coverage.hi_hz >
                     input[i].observation.coverage.lo_hz) return false;
        }
        for (size_t i=0; i<count; ++i) storage_[i]=input[i];
        count_=count; key_=key; revision_=revision;
        return true;
    }
    uint64_t revision() const { return revision_; }
    size_t count() const { return count_; }
    Change compare(const Sample& sample, Context active, SettingsKey key,
                   uint64_t now, uint64_t max_age, uint32_t delta_millidb) const {
        if (!revision_) return Change::Unknown;
        if (!same_key(key_,key) || !same_key(sample.settings,key))
            return Change::Incompatible;
        if (!current_sample(sample,active,key,now,max_age)) return Change::NotObserved;
        for (size_t i=0; i<count_; ++i) {
            const Sample& b=storage_[i];
            if (!same_region(b.observation.coverage,sample.observation.coverage)) continue;
            if (b.observation.unit != sample.observation.unit ||
                b.observation.calibration != sample.observation.calibration)
                return Change::Incompatible;
            if (!b.present && !sample.present) return Change::Quiet;
            if (!b.present && sample.present) return Change::New;
            if (b.present && !sample.present) return Change::Inactive;
            const int64_t d=int64_t(sample.observation.level_millidb)-
                            int64_t(b.observation.level_millidb);
            const uint64_t magnitude=uint64_t(d<0?-d:d);
            return magnitude>delta_millidb ? Change::Changed : Change::Known;
        }
        return Change::Unknown; // region not represented by the committed reference
    }
private:
    Sample* storage_;
    size_t capacity_, count_{};
    SettingsKey key_{};
    uint64_t revision_{};
};
struct HistoryEntry {
    Observation observation;
    Change change;
    uint64_t reference_revision;
};
class History {
public:
    History(HistoryEntry* storage,size_t capacity):storage_(storage),capacity_(capacity){}
    History(const History&)=delete;
    History& operator=(const History&)=delete;
    bool append(const HistoryEntry& entry) {
        if (!storage_ || size_==capacity_) return false;
        storage_[size_++]=entry;
        return true;
    }
    const HistoryEntry* at(size_t i) const { return i<size_ ? &storage_[i]:nullptr; }
    size_t size() const { return size_; }
    size_t capacity() const { return capacity_; }
    // Explicit operator action only, no implicit history overwrite.
    void clear() { size_=0; }
private:
    HistoryEntry* storage_;
    size_t capacity_,size_{};
};
// UI intent only; adapter must prove RX ownership, positive start/stop ACKs.
enum class RunState : uint8_t { Stopped, Starting, Active, Stopping, Fault };
class Session {
public:
    RunState state() const { return state_; }
    bool request_start(Context c) {
        if (state_!=RunState::Stopped || !valid_context(c) || c.epoch<=last_epoch_) return false;
        last_epoch_=c.epoch; active_=c; state_=RunState::Starting; return true;
    }
    bool start_ack(Context c,bool positive) {
        if (state_!=RunState::Starting || !same_context(active_,c)) return false;
        state_=positive?RunState::Active:RunState::Fault; return positive;
    }
    bool request_stop() {
        if (state_!=RunState::Active && state_!=RunState::Starting) return false;
        state_=RunState::Stopping; return true;
    }
    bool stop_ack(Context c,bool quiescent) {
        if (state_!=RunState::Stopping || !same_context(active_,c)) return false;
        state_=quiescent?RunState::Stopped:RunState::Fault; return quiescent;
    }
    bool recover(bool verified_quiescent) {
        if (state_!=RunState::Fault || !verified_quiescent) return false;
        state_=RunState::Stopped; return true;
    }
    bool live(Context c) const { return state_==RunState::Active && same_context(active_,c); }
private:
    RunState state_{RunState::Stopped};
    Context active_{};
    uint64_t last_epoch_{};
};
// Shared qualified geometry; only nominal planning, no claim of RF coverage.
using ScanGrid = neptun_module::Grid;
using ScanTile = neptun_module::Tile;
}
