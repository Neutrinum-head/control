/*
 * NEPTUN MULTIBAND A02-F1: independent five-row receiver UI.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef __UI_NEPTUN_MB_H__
#define __UI_NEPTUN_MB_H__

#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_navigation.hpp"
#include "event_m0.hpp"
#include "message.hpp"
#include "spec_an_sweep.hpp"
#include "neptun_mb_core.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace ui::external_app::neptun_mb {

class NeptunMultibandView : public View {
   public:
    explicit NeptunMultibandView(NavigationView& nav);
    ~NeptunMultibandView() override;
    void focus() override;
    void paint(Painter& painter) override;
    bool on_key(const KeyEvent key) override;
    bool on_encoder(const EncoderEvent delta) override;
    std::string title() const override { return "NEPTUN MULTIBAND"; }

   private:
    static constexpr std::size_t kBands = ::neptun_mb::kBandCount;
    static constexpr std::size_t kPoints = ::neptun_mb::kSweepPoints;
    NavigationView& nav_;
    ::spec_an::Sweep sweep_{};
    ::neptun_mb::Scheduler scheduler_{};
    std::array<bool, kBands> dirty_{{true, true, true, true, true}};
    bool full_redraw_{true};
    bool next_sweep_pending_{false};
    bool paused_{false};
    std::uint32_t last_paint_ms_{0};
    std::uint32_t completed_sweeps_{0};
    std::uint32_t dropped_sweeps_{0};
    std::array<Color, 29> column_buf_{};

    void start_current_band();
    void on_slice(const SpecAnSliceMessage& message);
    void on_frame_sync();
    void draw_full();
    void draw_header();
    void draw_band(std::size_t band, std::uint32_t now_ms);
    void draw_footer(std::uint32_t now_ms);

    MessageHandlerRegistration message_handler_captured{
        Message::ID::SpecAnCaptured,
        [this](const Message* const p) {
            this->sweep_.on_captured(*reinterpret_cast<const SpecAnCapturedMessage*>(p));
        }};

    MessageHandlerRegistration message_handler_slice{
        Message::ID::SpecAnSlice,
        [this](const Message* const p) {
            this->on_slice(*reinterpret_cast<const SpecAnSliceMessage*>(p));
        }};

    MessageHandlerRegistration message_handler_frame_sync{
        Message::ID::DisplayFrameSync,
        [this](const Message* const) {
            this->on_frame_sync();
        }};
};

}  // namespace ui::external_app::neptun_mb

#endif
