// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "native_records.hpp"
namespace neptun_cal {

enum class CalMode : uint8_t { Off = 0, Manual = 1, Auto = 2 };

struct RfContext {
    uint32_t rate_hz;
    uint8_t lna, vga, amp, flags;
    __attribute__((noipa)) RfContext() {
        volatile RfContext* self = this;
        self->rate_hz = 0; self->lna = 0; self->vga = 0; self->amp = 0; self->flags = 0;
    }
    static uint8_t pack_flags(const neptun_config::Channel& c) {
        return uint8_t((c.hann & 3u) | ((c.fft_shift & 3u) << 2u) | ((neptun_config::wide(c) ? 1u : 0u) << 4u));
    }
    void capture(const neptun_config::Channel& c) {
        rate_hz = neptun_config::sample_rate(c);
        lna = c.lna; vga = c.vga; amp = c.amp;
        flags = pack_flags(c);
    }
    bool matches(const neptun_config::Channel& c) const {
        return rate_hz == neptun_config::sample_rate(c) &&
               lna == c.lna && vga == c.vga && amp == c.amp &&
               flags == pack_flags(c);
    }
};

struct ManualCal {
    uint8_t mode;      // 0=OFF, 1=MANUAL, 2=AUTO (reserved for n-RF-CAL)
    uint8_t raw_ref;   // XX in 0..80 (representing XX - 80 dBFS)
    int16_t dbm_ref;   // AA in -120..0 dBm
    int16_t cached_k;  // K = AA - XX + 80, computed once on parameter change
    bool context_valid;
    RfContext context;

    __attribute__((noipa)) ManualCal() {
        volatile ManualCal* self = this;
        self->mode = 0;
        self->raw_ref = 40;
        self->dbm_ref = -40;
        self->cached_k = 0;
        self->context_valid = false;
    }
    void recompute() {
        cached_k = int16_t(int(dbm_ref) - int(raw_ref) + 80);
    }
    bool valid_params() const {
        return mode <= 2u && raw_ref <= 80u && dbm_ref >= -120 && dbm_ref <= 0;
    }
    bool active(const neptun_config::Channel& c) const {
        return mode == 1u && context_valid && context.matches(c);
    }
    int offset_db(const neptun_config::Channel& c) const {
        return active(c) ? int(cached_k) : 0;
    }
    // P(dBm) = X - 80 + K when MANUAL CAL is active and RF-context matches; else X - 80 (dBFS).
    int level_db(const neptun_config::Channel& c, uint8_t raw_x) const {
        return int(raw_x) - 80 + offset_db(c);
    }
    int h_level_db(const neptun_config::Channel& c, int8_t h_dbfs) const {
        return int(h_dbfs) + offset_db(c);
    }
    const char* unit_label(const neptun_config::Channel& c) const {
        return active(c) ? "dBm" : "dBFS";
    }
};

struct ManualCalRecord {
    static constexpr unsigned size = 52;
    uint8_t bytes[size];
};

__attribute__((noipa)) inline bool encode_manual_cal(ManualCalRecord& r, uint32_t gen, const ManualCal& cal) {
    if (!cal.valid_params()) return false;
    auto* p = r.bytes;
    for (unsigned i = 0; i < r.size; ++i) p[i] = 0;
    p[0] = 'N'; p[1] = 'M'; p[2] = 'C'; p[3] = '1';
    neptun_khz::put32(p + 4, gen);
    p[8] = cal.mode;
    p[9] = cal.raw_ref;
    p[10] = uint8_t(int(cal.dbm_ref) + 120);
    p[11] = cal.context_valid ? 1u : 0u;
    neptun_khz::put32(p + 12, cal.context.rate_hz);
    p[16] = cal.context.lna;
    p[17] = cal.context.vga;
    p[18] = cal.context.amp;
    p[19] = cal.context.flags;
    neptun_khz::put32(p + 48, neptun_khz::checksum(p, 48));
    return true;
}

__attribute__((noipa)) inline bool decode_manual_cal(const ManualCalRecord& r, ManualCal& cal) {
    const auto* p = r.bytes;
    if (p[0] != 'N' || p[1] != 'M' || p[2] != 'C' || p[3] != '1') return false;
    if (neptun_khz::get32(p + 48) != neptun_khz::checksum(p, 48)) return false;
    if (p[8] > 2u || p[9] > 80u || p[10] > 120u || p[11] > 1u) return false;
    for (unsigned i = 20; i < 48; ++i) if (p[i]) return false;
    ManualCal next;
    next.mode = p[8];
    next.raw_ref = p[9];
    next.dbm_ref = int16_t(int(p[10]) - 120);
    next.context_valid = p[11] != 0;
    next.context.rate_hz = neptun_khz::get32(p + 12);
    next.context.lna = p[16];
    next.context.vga = p[17];
    next.context.amp = p[18];
    next.context.flags = p[19];
    next.recompute();
    cal = next;
    return true;
}

}
