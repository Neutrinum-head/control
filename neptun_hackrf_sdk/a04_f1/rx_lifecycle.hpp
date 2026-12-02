// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

namespace neptun_rx {
enum class State : uint8_t { Idle, Starting, Running, Stopping, Quiescent, Fault };
enum class Restart : uint8_t { ColdOnly, Qualified };

// Observations must come from the qualified adapter for the same session.
// This value type does not observe hardware or implement IPC/synchronization.
struct Completion {
    bool worker_stopped{false};
    bool peripheral_quiet{false};
    bool callbacks_retired{false};
    bool publisher_stopped{false};
    constexpr bool complete() const {
        return worker_stopped && peripheral_quiet && callbacks_retired && publisher_stopped;
    }
};

// Single serialized owner. Session identifiers are nonzero, strictly increasing,
// and never wrap within the lifetime of the owner. Fault is deliberately sticky.
class Lifecycle {
public:
    constexpr explicit Lifecycle(Restart restart = Restart::ColdOnly) : restart_{restart} {}
    constexpr State state() const { return state_; }
    constexpr uint32_t session() const { return session_; }
    constexpr bool exit_allowed() const {
        return state_ == State::Idle || state_ == State::Quiescent;
    }
    constexpr bool release_allowed() const { return state_ == State::Quiescent; }
    constexpr bool start(uint32_t id) {
        if (!id || id <= session_) return false;
        if (state_ != State::Idle &&
            !(state_ == State::Quiescent && restart_ == Restart::Qualified)) return false;
        session_ = id;
        state_ = State::Starting;
        return true;
    }
    constexpr bool ready(uint32_t id) {
        if (!current(id) || state_ != State::Starting) return false;
        state_ = State::Running;
        return true;
    }
    constexpr bool stop(uint32_t id) {
        if (!current(id)) return false;
        if (state_ == State::Stopping || state_ == State::Quiescent) return true;
        if (state_ != State::Starting && state_ != State::Running) return false;
        state_ = State::Stopping;
        return true;
    }
    constexpr bool confirm(uint32_t id, Completion evidence) {
        if (!current(id) || !evidence.complete()) return false;
        if (state_ == State::Quiescent) return true;
        if (state_ != State::Stopping) return false;
        state_ = State::Quiescent;
        return true;
    }
    constexpr bool fault(uint32_t id) {
        if (!current(id)) return false;
        if (state_ == State::Fault) return true;
        if (state_ != State::Starting && state_ != State::Running && state_ != State::Stopping)
            return false;
        state_ = State::Fault;
        return true;
    }
private:
    constexpr bool current(uint32_t id) const { return id != 0 && id == session_; }
    Restart restart_;
    State state_{State::Idle};
    uint32_t session_{0};
};
} // namespace neptun_rx
