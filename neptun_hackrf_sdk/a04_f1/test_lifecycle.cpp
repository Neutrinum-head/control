// SPDX-License-Identifier: GPL-2.0-or-later
#include "rx_lifecycle.hpp"
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace neptun_rx;
static unsigned checks = 0;
static void check(bool pass, int line) {
    ++checks;
    if (!pass) { std::fprintf(stderr, "FAIL line %d\n", line); std::exit(1); }
}
#define CHECK(x) check((x), __LINE__)
constexpr Completion complete{true, true, true, true};

static void normal() {
    Lifecycle x;
    CHECK(x.exit_allowed() && !x.release_allowed());
    CHECK(!x.start(0)); CHECK(!x.stop(0)); CHECK(!x.confirm(0, complete));
    CHECK(x.start(1)); CHECK(x.state() == State::Starting);
    CHECK(!x.exit_allowed() && !x.release_allowed());
    CHECK(!x.start(2)); CHECK(!x.confirm(1, complete)); CHECK(!x.ready(2));
    CHECK(x.ready(1)); CHECK(!x.ready(1)); CHECK(x.state() == State::Running);
    CHECK(!x.confirm(1, complete)); CHECK(x.stop(1)); CHECK(x.stop(1));
    CHECK(x.state() == State::Stopping); CHECK(!x.exit_allowed());
    for (unsigned mask = 0; mask < 15; ++mask) {
        const Completion partial{bool(mask & 1u), bool(mask & 2u), bool(mask & 4u), bool(mask & 8u)};
        CHECK(!x.confirm(1, partial)); CHECK(!x.release_allowed());
    }
    CHECK(!x.confirm(2, complete)); CHECK(x.confirm(1, complete));
    CHECK(x.state() == State::Quiescent); CHECK(x.release_allowed() && x.exit_allowed());
    CHECK(x.stop(1)); CHECK(x.confirm(1, complete)); CHECK(!x.start(2));
}

static void faults() {
    for (unsigned stage = 0; stage < 3; ++stage) {
        Lifecycle x{Restart::Qualified};
        CHECK(x.start(7));
        if (stage >= 1) CHECK(x.ready(7));
        if (stage >= 2) CHECK(x.stop(7));
        CHECK(!x.fault(6)); CHECK(x.fault(7)); CHECK(x.fault(7));
        CHECK(x.state() == State::Fault);
        CHECK(!x.release_allowed() && !x.exit_allowed());
        CHECK(!x.confirm(7, complete)); CHECK(!x.ready(7)); CHECK(!x.stop(7));
        CHECK(!x.start(8));
    }
}

static void repeat() {
    Lifecycle x{Restart::Qualified};
    for (uint32_t id = 1; id <= 1000; ++id) {
        CHECK(x.start(id)); CHECK(x.session() == id);
        if (id > 1) { CHECK(!x.ready(id-1)); CHECK(!x.stop(id-1)); CHECK(!x.fault(id-1)); }
        // STOP before any data/ready is also valid.
        if (id & 1u) CHECK(x.ready(id));
        CHECK(x.stop(id)); CHECK(x.stop(id)); CHECK(!x.ready(id));
        CHECK(!x.confirm(id-1, complete)); CHECK(x.confirm(id, complete));
        CHECK(x.exit_allowed() && x.release_allowed()); CHECK(!x.start(id));
    }
    const auto max = std::numeric_limits<uint32_t>::max();
    CHECK(x.start(max)); CHECK(x.stop(max)); CHECK(x.confirm(max, complete));
    CHECK(!x.start(0)); CHECK(!x.start(1)); CHECK(!x.start(max));
}

// Traverse all short event traces against independent safety invariants.
static void explore(Lifecycle x, unsigned depth) {
    if (!depth) return;
    for (unsigned event = 0; event < 10; ++event) {
        auto y = x;
        bool accepted = false;
        const auto s = x.state();
        const auto id = x.session();
        if (event == 0) accepted = y.start(id+1);
        else if (event == 1) accepted = y.start(id);
        else if (event == 2) accepted = y.ready(id);
        else if (event == 3) accepted = y.stop(id);
        else if (event == 4) accepted = y.confirm(id, complete);
        else if (event == 5) accepted = y.confirm(id, {true,true,false,true});
        else if (event == 6) accepted = y.fault(id);
        else if (event == 7) accepted = y.confirm(id+1, complete);
        else if (event == 8) accepted = y.fault(id+1);
        else accepted = y.stop(id+1);
        if (!accepted) CHECK(y.state() == s && y.session() == id);
        CHECK(y.release_allowed() == (y.state() == State::Quiescent));
        CHECK(y.exit_allowed() == (y.state() == State::Idle || y.state() == State::Quiescent));
        if (s == State::Fault) CHECK(y.state() == State::Fault);
        if (s != State::Quiescent && y.release_allowed())
            CHECK(event == 4 && s == State::Stopping && id != 0);
        if (y.session() != id) CHECK(event == 0 && y.state() == State::Starting && y.session() > id);
        explore(y, depth-1);
    }
}
int main() {
    normal(); faults(); repeat();
    explore(Lifecycle{}, 5); explore(Lifecycle{Restart::Qualified}, 5);
    std::printf("A04-F1 LIFECYCLE HOST PASS: %u checks\n", checks);
}
