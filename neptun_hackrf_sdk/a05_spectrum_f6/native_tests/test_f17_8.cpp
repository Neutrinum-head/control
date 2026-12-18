// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdio>
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
namespace neptun_config_wire {constexpr unsigned offset=432;}
#include "csv_wire.hpp"
#include "native_ui.hpp"
#include "native_setup_cursor.hpp"

int main() {
    using namespace neptun_a05;
    using namespace neptun_cal;

    // 1. Coordinate-only DELTA works with zero spectral data
    Markers m;
    m.a_khz = 95000;
    m.b_khz = 105000;
    m.level = -35;
    m.level2 = -55;
    assert(window_delta_khz(m) == 10000);
    assert(window_delta_db(m) == -20);
    m.b_khz = 90000;
    assert(window_delta_khz(m) == -5000);

    // 2. ManualCal K = AA - XX + 80 and P(dBm) = X - 80 + K
    neptun_config::Channel c;
    ManualCal cal;
    assert(cal.mode == 0 && !cal.active(c));
    assert(cal.level_db(c, 40) == -40);

    assert(edit_manual_cal(c, cal, 11, 1, false)); // OFF -> MANUAL
    assert(cal.mode == 1 && cal.active(c));
    cal.raw_ref = 30;  // XX = 30 (-50 dBFS)
    cal.dbm_ref = -20; // AA = -20 dBm
    cal.recompute();   // K = -20 - 30 + 80 = +30
    assert(cal.cached_k == 30);
    assert(cal.level_db(c, 30) == -20);
    assert(cal.level_db(c, 80) == 30);
    assert(cal.h_level_db(c, -40) == -10);

    // 3. RF-context invalidation on incompatible parameter change
    auto c2 = c;
    c2.lna = 24;
    assert(!cal.active(c2));
    assert(cal.level_db(c2, 30) == -50); // Falls back to dBFS when RF context differs

    // 4. ManualCalRecord round-trip and single-bit fault rejection
    ManualCalRecord rec{};
    assert(encode_manual_cal(rec, 7, cal));
    ManualCal decoded;
    assert(decode_manual_cal(rec, decoded));
    assert(decoded.mode == cal.mode && decoded.raw_ref == 30 && decoded.dbm_ref == -20 && decoded.cached_k == 30);
    assert(decoded.active(c) && !decoded.active(c2));
    rec.bytes[9] ^= 1u;
    assert(!decode_manual_cal(rec, decoded));

    // 5. SetupCursor includes RF CAL (11), RAW (12), dBm (13)
    assert(SetupCursor::count == 12);
    assert(SetupCursor::field_at(9) == 11);
    assert(SetupCursor::field_at(10) == 12);
    assert(SetupCursor::field_at(11) == 13);
    assert(SetupCursor::hit(10, 8 * 16) == 10);
    assert(SetupCursor::hit(150, 8 * 16) == 11);

    std::printf("F17.8 WINDOW MEASUREMENT & MANUAL CAL PASS\n");
    return 0;
}
