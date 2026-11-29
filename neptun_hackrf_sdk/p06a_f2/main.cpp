// SPDX-License-Identifier: GPL-2.0-or-later
// NEPTUN SDK P06-A F2: stock Button and View event bubbling.
// No Button subclass, no direct highlight calls, no RF or storage.
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_navigation.hpp"
#include "external_app.hpp"

namespace ui::external_app::neptun_ui_lab {

constexpr uint16_t add_saturated(uint16_t value, uint32_t delta) {
    return delta > 9999u - value ? 9999 : static_cast<uint16_t>(value + delta);
}
constexpr uint32_t magnitude(int32_t delta) {
    return delta < 0 ? 0u - static_cast<uint32_t>(delta) : static_cast<uint32_t>(delta);
}
struct TouchLatch {
    bool active{false};
    constexpr bool start() {
        if (active) return false;
        active = true;
        return true;
    }
    constexpr bool end() {
        if (!active) return false;
        active = false;
        return true;
    }
};
constexpr bool touch_latch_test() {
    TouchLatch x{};
    return !x.end() && x.start() && !x.start() && x.end() &&
           !x.end() && x.start() && x.end();
}
static_assert(add_saturated(0, 1) == 1 && add_saturated(9998, 2) == 9999);
static_assert(add_saturated(9999, 0xffffffffu) == 9999);
static_assert(magnitude(0) == 0 && magnitude(-3) == 3 && magnitude(5) == 5);
static_assert(magnitude(-2147483647 - 1) == 2147483648u);
static_assert(touch_latch_test());

class InputLabView final : public View {
public:
    explicit InputLabView(NavigationView& nav);
    void focus() override;
    std::string title() const override { return "INPUT P06A-F2"; }
    bool on_key(KeyEvent key) override;
    bool on_encoder(EncoderEvent delta) override;
    void touch_start();
    void touch_end();
private:
    void render(Text& row, const char* prefix, uint16_t value);
    void record(unsigned index, Text& row, const char* prefix,
                const char* event, uint32_t delta = 1);
    void reset_all();

    uint16_t counts_[9]{};
    TouchLatch touch_{};
    Text heading{{8, 4, 224, 16}, "INPUT DIAGNOSTICS"};
    Text up{{8, 24, 224, 16}, "KEY UP     0000"};
    Text down{{8, 42, 224, 16}, "KEY DOWN   0000"};
    Text left{{8, 60, 224, 16}, "KEY LEFT   0000"};
    Text right{{8, 78, 224, 16}, "KEY RIGHT  0000"};
    Text select{{8, 96, 224, 16}, "KEY SELECT 0000"};
    Text enc_plus{{8, 114, 224, 16}, "ENC +      0000"};
    Text enc_minus{{8, 132, 224, 16}, "ENC -      0000"};
    Text touch_press{{8, 150, 224, 16}, "TOUCH START0000"};
    Text touch_release{{8, 168, 224, 16}, "TOUCH END  0000"};
    Button pad{{8, 188, 224, 32}, "INPUT CAPTURE"};
    Button reset{{8, 226, 108, 30}, "RESET"};
    Button exit{{124, 226, 108, 30}, "EXIT"};
    Text last{{8, 262, 224, 16}, "LAST: NONE"};
    Text build{{8, 280, 224, 16}, "P06A-F2 / PAD FOCUS"};
};

InputLabView::InputLabView(NavigationView& nav) {
    add_children({&heading, &up, &down, &left, &right, &select,
                  &enc_plus, &enc_minus, &touch_press, &touch_release,
                  &pad, &reset, &exit, &last, &build});
    // Do not assign pad.on_select/on_dir: unhandled keys bubble to this View.
    // The pinned dispatcher may deliver Touch Start twice.
    pad.on_touch_press = [this](Button&) {
        if (touch_.start()) {
            pad.focus();
            touch_start();
        }
    };
    pad.on_touch_release = [this](Button&) {
        if (touch_.end()) touch_end();
    };
    reset.on_select = [this](Button&) { reset_all(); pad.focus(); };
    exit.on_select = [&nav](Button&) { nav.pop(); };
}
void InputLabView::focus() { pad.focus(); }
void InputLabView::render(Text& row, const char* prefix, uint16_t value) {
    char line[16]{};
    for (unsigned i = 0; i < 11; ++i) line[i] = prefix[i];
    for (int i = 14; i >= 11; --i) {
        line[i] = static_cast<char>('0' + value % 10);
        value /= 10;
    }
    row.set(std::string_view{line, 15});
}
void InputLabView::record(unsigned index, Text& row, const char* prefix,
                          const char* event, uint32_t delta) {
    counts_[index] = add_saturated(counts_[index], delta);
    render(row, prefix, counts_[index]);
    last.set(event);
}
bool InputLabView::on_key(KeyEvent key) {
    if (key == KeyEvent::Up) {
        record(0, up, "KEY UP     ", "LAST: UP");
    } else if (key == KeyEvent::Down) {
        record(1, down, "KEY DOWN   ", "LAST: DOWN");
    } else if (key == KeyEvent::Left) {
        record(2, left, "KEY LEFT   ", "LAST: LEFT");
    } else if (key == KeyEvent::Right) {
        record(3, right, "KEY RIGHT  ", "LAST: RIGHT");
    } else if (key == KeyEvent::Select) {
        record(4, select, "KEY SELECT ", "LAST: SELECT");
    } else {
        // Never consume Back/DFU or other system keys.
        return false;
    }
    return true;
}
bool InputLabView::on_encoder(EncoderEvent delta) {
    if (delta > 0) record(5, enc_plus, "ENC +      ", "LAST: ENC +", magnitude(delta));
    else if (delta < 0) record(6, enc_minus, "ENC -      ", "LAST: ENC -", magnitude(delta));
    return true;
}
void InputLabView::touch_start() {
    record(7, touch_press, "TOUCH START", "LAST: TOUCH DN");
}
void InputLabView::touch_end() {
    record(8, touch_release, "TOUCH END  ", "LAST: TOUCH UP");
}
void InputLabView::reset_all() {
    for (auto& value : counts_) value = 0;
    render(up, "KEY UP     ", 0);
    render(down, "KEY DOWN   ", 0);
    render(left, "KEY LEFT   ", 0);
    render(right, "KEY RIGHT  ", 0);
    render(select, "KEY SELECT ", 0);
    render(enc_plus, "ENC +      ", 0);
    render(enc_minus, "ENC -      ", 0);
    render(touch_press, "TOUCH START", 0);
    render(touch_release, "TOUCH END  ", 0);
    touch_.active = false;
    last.set("LAST: NONE");
}
void initialize_app(NavigationView& nav) { nav.push<InputLabView>(); }
}

extern "C" {
__attribute__((section(".external_app.app_neptun_ui_lab.application_information"), used))
application_information_t _application_information_neptun_ui_lab = {
    (uint8_t*)0, ui::external_app::neptun_ui_lab::initialize_app,
    CURRENT_HEADER_VERSION, VERSION_MD5, "NEPTUN P06A-F2",
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v, app_location_t::UTILITIES, -1,
    {0,0,0,0}, 0
};
}
