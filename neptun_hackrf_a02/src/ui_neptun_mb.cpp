/*
 * NEPTUN MULTIBAND A02 display and radio glue for Mayhem n_261104.
 * Pure RX. One receiver, five separate cached frequency windows.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "ui_neptun_mb.hpp"

#include "baseband_api.hpp"
#include "portapack.hpp"
#include "radio.hpp"
#include "receiver_model.hpp"
#include "ui_font_fixed_5x8.hpp"
#include "ui_font_fixed_8x16.hpp"

#include <algorithm>
#include <array>
#include <cstdio>

using namespace portapack;
using namespace ::spec_an;
extern ui::SystemView* system_view_ptr;

namespace ui::external_app::neptun_mb {
namespace {
constexpr Color c_black{0, 0, 0};
constexpr Color c_white{235, 235, 235};
constexpr Color c_dim{150, 150, 150};
constexpr Color c_border{45, 60, 80};
constexpr Color c_trace{20, 225, 205};
constexpr Color c_active{255, 220, 0};
constexpr Color c_valid{0, 225, 95};
constexpr Color c_stale{245, 170, 45};
constexpr Color c_unknown{125, 125, 135};
constexpr Color c_disabled{68, 68, 70};
constexpr int kHeaderH = 20;
constexpr int kRowH = 40;
constexpr int kPlotX = 76;
constexpr int kPlotW = 244;
constexpr int kPlotH = 29;
constexpr int kFooterY = 222;
constexpr int kClipDb = 40; // Fixed vertical scale: 0..40 dB above 25th percentile floor.
constexpr std::uint8_t kLna = 24;
constexpr std::uint8_t kVga = 34;

std::int16_t percentile_floor(const std::array<std::int16_t, ::neptun_mb::kSweepPoints>& samples) {
    auto scratch = samples;
    auto q = scratch.begin() + scratch.size() / 4;
    std::nth_element(scratch.begin(), q, scratch.end());
    return *q;
}

const char* status_text(::neptun_mb::Validity state) {
    switch (state) {
        case ::neptun_mb::Validity::Valid: return "OK";
        case ::neptun_mb::Validity::Stale: return "OLD";
        case ::neptun_mb::Validity::Disabled: return "OFF";
        default: return "---";
    }
}

Color status_color(::neptun_mb::Validity state) {
    switch (state) {
        case ::neptun_mb::Validity::Valid: return c_valid;
        case ::neptun_mb::Validity::Stale: return c_stale;
        case ::neptun_mb::Validity::Disabled: return c_disabled;
        default: return c_unknown;
    }
}
}  // namespace

NeptunMultibandView::NeptunMultibandView(NavigationView& nav) : nav_(nav) {
    set_focusable(true);
    scheduler_.reset();
    display.set_landscape(true, false);
    system_view_ptr->set_app_fullscreen(true);

    baseband::run_image(portapack::spi_flash::image_tag_spec_an);
    radio::set_fast_retune(true);
    receiver_model.set_squelch_level(0);
    receiver_model.enable();
    // All transmitted signals are out of scope. RF AMP is forced OFF.
    receiver_model.set_rf_amp(false);
    receiver_model.set_lna(kLna);
    receiver_model.set_vga(kVga);
    start_current_band();
}

NeptunMultibandView::~NeptunMultibandView() {
    sweep_.stop();
    radio::set_fast_retune(false);
    receiver_model.set_sampling_rate(3'072'000);
    receiver_model.disable();
    baseband::shutdown();
    if (display.is_landscape()) display.set_landscape(false);
    display.fill_rectangle(display.screen_rect(), c_black);
    system_view_ptr->set_app_fullscreen(false);
    system_view_ptr->set_dirty();
}

void NeptunMultibandView::focus() { View::focus(); }

void NeptunMultibandView::paint(Painter&) { full_redraw_ = true; }

bool NeptunMultibandView::on_key(const KeyEvent key) {
    if (key == KeyEvent::Back) {
        nav_.pop();
        return true;
    }
    if (key == KeyEvent::Select) {
        paused_ = !paused_;
        if (paused_) {
            sweep_.stop();
            next_sweep_pending_ = false;
        } else {
            next_sweep_pending_ = false;
            scheduler_.begin();
            start_current_band();
        }
        full_redraw_ = true;
        return true;
    }
    // Optional Band 20 switch (physical Up/Down; in landscape mapping varies).
    if (key == KeyEvent::Up || key == KeyEvent::Down) {
        const bool was_on = scheduler_.enabled(0);
        scheduler_.set_band_enabled(0, !was_on);
        dirty_[0] = true;
        return true;
    }
    return false;
}

bool NeptunMultibandView::on_encoder(const EncoderEvent) { return false; }

void NeptunMultibandView::start_current_band() {
    if (paused_) return;
    const auto& band = ::neptun_mb::kBandDefs[scheduler_.current_band()];
    ::spec_an::Sweep::Params p{};
    p.start = band.start_hz;
    p.span = band.stop_hz - band.start_hz;
    p.points = static_cast<std::uint16_t>(kPoints);
    p.layout = ::spec_an::kDefaultLayout;
    p.rbw_idx = 0;
    p.avg = 1;
    p.window = ::spec_an::Window::BlackmanHarris;
    p.detector = ::spec_an::Detector::Peak;
    p.settle_us = ::spec_an::kSettleDefaultUs;
    p.continuous = false;
    p.raise_start = false;
    p.frame_paced = false;
    p.wait_for_read = true;
    sweep_.start(p);
    dirty_[scheduler_.current_band()] = true;
}

void NeptunMultibandView::on_slice(const SpecAnSliceMessage& message) {
    if (paused_) return;
    const std::int16_t* src = sweep_.accept(message);
    if (!src) return;  // Stale generation or duplicate reply.
    scheduler_.ingest(src, message.px_begin, message.px_end);
    if (message.last) {
        const auto i = scheduler_.current_band();
        const bool ok = scheduler_.complete(sweep_.sweep_complete(), chTimeNow());
        if (ok) ++completed_sweeps_;
        else ++dropped_sweeps_;
        dirty_[i] = true;
        next_sweep_pending_ = true;  // Defer reconfigure until the frame event.
    }
}

void NeptunMultibandView::on_frame_sync() {
    if (!paused_) sweep_.on_frame();
    if (next_sweep_pending_ && !paused_) {
        next_sweep_pending_ = false;
        scheduler_.advance();
        start_current_band();
    }
    const std::uint32_t now = chTimeNow();
    if (full_redraw_) {
        draw_full();
        last_paint_ms_ = now;
    } else if (static_cast<std::uint32_t>(now - last_paint_ms_) >= 250) {
        for (std::size_t i = 0; i < kBands; ++i) draw_band(i, now);
        draw_footer(now);
        last_paint_ms_ = now;
    }
}

void NeptunMultibandView::draw_full() {
    display.fill_rectangle({0, 0, 320, 240}, c_black);
    draw_header();
    const auto now = static_cast<std::uint32_t>(chTimeNow());
    for (std::size_t i = 0; i < kBands; ++i) draw_band(i, now);
    draw_footer(now);
    full_redraw_ = false;
}

void NeptunMultibandView::draw_header() {
    Painter p;
    display.fill_rectangle({0, 0, 320, kHeaderH}, c_black);
    p.draw_string({3, 2}, font::fixed_8x16, c_active, c_black, "NEPTUN MB A02");
    p.draw_string({186, 4}, font::fixed_5x8, c_valid, c_black, "FDD UPLINK / RX");
}

void NeptunMultibandView::draw_band(std::size_t i, std::uint32_t now_ms) {
    const int y = kHeaderH + static_cast<int>(i) * kRowH;
    const auto& d = ::neptun_mb::kBandDefs[i];
    const auto& snap = scheduler_.snapshot(i);
    const auto state = scheduler_.validity(i, now_ms);
    Painter p;
    display.fill_rectangle({0, y, 320, kRowH - 1}, c_black);
    display.fill_rectangle({0, y, 320, 1}, c_border);

    const Color label_color = i == scheduler_.current_band() ? c_active : c_white;
    p.draw_string({3, y + 2}, font::fixed_5x8, label_color, c_black, d.label);
    char freq_line[24];
    const unsigned begin_mhz = static_cast<unsigned>(d.start_hz / 1'000'000);
    const unsigned end_mhz = static_cast<unsigned>(d.stop_hz / 1'000'000);
    std::snprintf(freq_line, sizeof(freq_line), "%u-%u", begin_mhz, end_mhz);
    p.draw_string({3, y + 13}, font::fixed_5x8, c_dim, c_black, freq_line);
    char age_line[24];
    const auto age = scheduler_.age_ms(i, now_ms);
    if (state == ::neptun_mb::Validity::Valid || state == ::neptun_mb::Validity::Stale)
        std::snprintf(age_line, sizeof(age_line), "%s %lus", status_text(state), static_cast<unsigned long>(age / 1000));
    else
        std::snprintf(age_line, sizeof(age_line), "%s", status_text(state));
    p.draw_string({3, y + 27}, font::fixed_5x8, status_color(state), c_black, age_line);

    const bool has_data = snap.has_complete && state != ::neptun_mb::Validity::Disabled;
    const std::int16_t floor_cdb = has_data ? percentile_floor(snap.power_cdbfs) : 0;
    for (int px = 0; px < kPlotW; ++px) {
        for (int py = 0; py < kPlotH; ++py)
            column_buf_[py] = (py % 8 == 0 || px % 40 == 0) ? c_border : c_black;
        if (has_data) {
            const std::size_t x0 = static_cast<std::size_t>(px) * kPoints / kPlotW;
            const std::size_t x1 = std::max<std::size_t>(x0 + 1, static_cast<std::size_t>(px + 1) * kPoints / kPlotW);
            std::int16_t peak = snap.power_cdbfs[x0];
            for (std::size_t sx = x0 + 1; sx < x1 && sx < kPoints; ++sx)
                peak = std::max(peak, snap.power_cdbfs[sx]);
            const int delta = std::clamp<int>((peak - static_cast<int>(floor_cdb)) / 100, 0, kClipDb);
            const int h = delta * (kPlotH - 1) / kClipDb;
            for (int py = kPlotH - 1 - h; py < kPlotH; ++py)
                column_buf_[py] = (state == ::neptun_mb::Validity::Valid) ? c_trace : c_dim;
        }
        display.start_pixels({kPlotX + px, y + 8, 1, kPlotH});
        display.stream_pixels(column_buf_.data(), kPlotH);
    }
    dirty_[i] = false;
}

void NeptunMultibandView::draw_footer(std::uint32_t now_ms) {
    (void)now_ms;
    Painter p;
    display.fill_rectangle({0, kFooterY, 320, 18}, c_black);
    char footer[64];
    std::snprintf(footer, sizeof(footer), "%s  LNA%u VGA%u AMP OFF  OK%lu ERR%lu",
                  paused_ ? "HOLD" : "SCAN",
                  static_cast<unsigned>(kLna), static_cast<unsigned>(kVga),
                  static_cast<unsigned long>(completed_sweeps_),
                  static_cast<unsigned long>(dropped_sweeps_));
    p.draw_string({2, kFooterY + 2}, font::fixed_5x8, c_white, c_black, footer);
}

}  // namespace ui::external_app::neptun_mb
