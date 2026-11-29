// SPDX-License-Identifier: GPL-2.0-or-later
// NEPTUN SDK P06-C-F2: restore stock RTC subscription; source-local size-inlining experiment.
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_navigation.hpp"
#include "external_app.hpp"
#include "event_m0.hpp"
#include "rtc_time.hpp"
#include "ch.h"

namespace ui::external_app::neptun_ui_lab {

constexpr uint32_t cap = 999999u;
constexpr uint32_t sat_add(uint32_t a, uint32_t b, uint32_t limit) {
    return b > limit - a ? limit : a + b;
}
constexpr uint32_t delta(uint32_t now, uint32_t before) { return now - before; }
static_assert(CH_FREQUENCY == 1000, "P06C-F2 requires a 1 ms OS tick");
static_assert(sizeof(systime_t) == 4 && systime_t(-1) > 0);
static_assert(delta(3u, 0xfffffffeu) == 5u);
static_assert(sat_add(999998, 2, cap) == cap);
static_assert(sat_add(0, 1, cap) == 1);

class EventLabView final : public View {
public:
    explicit EventLabView(NavigationView& nav);
    ~EventLabView() override;
    std::string title() const override { return "EVENT LAB P06C-F2"; }
    void focus() override { start_button.focus(); }
private:
    void start();
    void stop();
    void reset();
    void frame_sync();
    void rtc_tick();
    void accrue(uint32_t now);
    void refresh();
    void render(Text& row, uint32_t n);

    bool running_{false};
    bool have_frame_{false};
    bool have_interval_{false};
    uint32_t active_ms_{0}, sample_at_{0}, last_frame_{0}, last_refresh_{0};
    uint32_t frames_{0}, rtc_ticks_{0}, updates_{0};
    uint32_t last_ms_{0}, min_ms_{0}, max_ms_{0};
    SignalToken rtc_token_{};

    Text heading{{8,4,224,16}, "SYSTEM EVENT MONITOR"};
    Text active_label{{8,28,144,16}, "ACTIVE s"};
    Text active_value{{176,28,56,16}, "000000"};
    Text frame_label{{8,50,144,16}, "FRAME MSG"};
    Text frame_value{{176,50,56,16}, "000000"};
    Text rtc_label{{8,72,144,16}, "RTC TICKS"};
    Text rtc_value{{176,72,56,16}, "000000"};
    Text update_label{{8,94,144,16}, "UI REFRESH"};
    Text update_value{{176,94,56,16}, "000000"};
    Text last_label{{8,116,144,16}, "LAST ms"};
    Text last_value{{176,116,56,16}, "------"};
    Text min_label{{8,138,144,16}, "MIN ms"};
    Text min_value{{176,138,56,16}, "------"};
    Text max_label{{8,160,144,16}, "MAX ms"};
    Text max_value{{176,160,56,16}, "------"};
    Text status{{8,185,224,16}, "STOPPED"};
    Button start_button{{8,210,108,30}, "START"};
    Button stop_button{{124,210,108,30}, "STOP"};
    Button reset_button{{8,245,108,30}, "RESET"};
    Button exit_button{{124,245,108,30}, "EXIT"};
    Text build{{8,280,224,16}, "P06C-F2 / UI EVENTS"};

    // One registration per Message::ID. Declared last to unregister before widgets.
    MessageHandlerRegistration frame_handler{
        Message::ID::DisplayFrameSync,
        [this](const Message* const) { frame_sync(); }
    };
};

EventLabView::EventLabView(NavigationView& nav) {
    add_children({&heading, &active_label, &active_value, &frame_label, &frame_value,
        &rtc_label, &rtc_value, &update_label, &update_value, &last_label, &last_value,
        &min_label, &min_value, &max_label, &max_value, &status, &start_button,
        &stop_button, &reset_button, &exit_button, &build});
    start_button.on_select = [this](Button&) { start(); };
    stop_button.on_select = [this](Button&) { stop(); };
    reset_button.on_select = [this](Button&) { reset(); };
    exit_button.on_select = [&nav](Button&) { nav.pop(); };
    rtc_token_ = rtc_time::signal_tick_second += [this]() { rtc_tick(); };
}

EventLabView::~EventLabView() {
    running_ = false;
    rtc_time::signal_tick_second -= rtc_token_;
    // frame_handler destructor unregisters automatically, before child destruction.
}

void EventLabView::accrue(uint32_t now) {
    active_ms_ = sat_add(active_ms_, delta(now, sample_at_), 999999999u);
    sample_at_ = now;
}
void EventLabView::start() {
    if (running_) return;
    sample_at_ = last_refresh_ = chTimeNow();
    have_frame_ = false;  // never measure a paused interval
    running_ = true;
    status.set("RUNNING");
    refresh();
}
void EventLabView::stop() {
    if (!running_) return;
    accrue(chTimeNow());
    running_ = false;
    have_frame_ = false;
    status.set("STOPPED");
    refresh();
}
void EventLabView::reset() {
    running_ = false;
    have_frame_ = have_interval_ = false;
    active_ms_ = frames_ = rtc_ticks_ = updates_ = 0;
    last_ms_ = min_ms_ = max_ms_ = 0;
    status.set("STOPPED");
    refresh();
}
void EventLabView::rtc_tick() {
    if (running_) rtc_ticks_ = sat_add(rtc_ticks_, 1, cap);
}
void EventLabView::frame_sync() {
    if (!running_) return;
    const uint32_t now = chTimeNow();
    accrue(now);
    frames_ = sat_add(frames_, 1, cap);
    if (have_frame_) {
        last_ms_ = delta(now, last_frame_);
        if (!have_interval_ || last_ms_ < min_ms_) min_ms_ = last_ms_;
        if (!have_interval_ || last_ms_ > max_ms_) max_ms_ = last_ms_;
        have_interval_ = true;
    }
    last_frame_ = now;
    have_frame_ = true;
    // UI snapshot request count, not physical LCD refresh count.
    if (delta(now, last_refresh_) >= 250u) {
        last_refresh_ = now;
        updates_ = sat_add(updates_, 1, cap);
        refresh();
    }
}
void EventLabView::render(Text& row, uint32_t n) {
    if (n > cap) n = cap;
    char digits[6];
    for (int i=5; i>=0; --i) {
        digits[i] = static_cast<char>('0' + n % 10);
        n /= 10;
    }
    row.set(std::string_view{digits, sizeof(digits)});
}
void EventLabView::refresh() {
    render(active_value, active_ms_ / 1000u);
    render(frame_value, frames_);
    render(rtc_value, rtc_ticks_);
    render(update_value, updates_);
    if (have_interval_) {
        render(last_value, last_ms_);
        render(min_value, min_ms_);
        render(max_value, max_ms_);
    } else {
        last_value.set("------");
        min_value.set("------");
        max_value.set("------");
    }
}
void initialize_app(NavigationView& nav) { nav.push<EventLabView>(); }
}

extern "C" {
__attribute__((section(".external_app.app_neptun_ui_lab.application_information"), used))
application_information_t _application_information_neptun_ui_lab = {
    (uint8_t*)0, ui::external_app::neptun_ui_lab::initialize_app,
    CURRENT_HEADER_VERSION, VERSION_MD5, "NEPTUN P06C-F2",
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v, app_location_t::UTILITIES, -1,
    {0,0,0,0}, 0
};
}
