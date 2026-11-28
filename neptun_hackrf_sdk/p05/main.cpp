// SPDX-License-Identifier: GPL-2.0-or-later
// NEPTUN SDK UI LAB P05: neutral widget and lifecycle probe.
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_navigation.hpp"
#include "external_app.hpp"

namespace ui::external_app::neptun_ui_lab {
class UiLabView final : public View {
public:
    explicit UiLabView(NavigationView& nav);
    void focus() override;
    std::string title() const override { return "UI LAB P05"; }
private:
    void refresh_counter();
    uint16_t count_{0};
    Text label{{8, 24, 224, 16}, "NEPTUN SDK"};
    Text baseline{{8, 48, 224, 16}, "n_261104 / PRALINE"};
    Text caption{{8, 80, 224, 16}, "COUNTER"};
    Text counter{{96, 104, 64, 16}, "0000"};
    Button increment{{40, 136, 160, 32}, "INCREMENT"};
    Button reset{{40, 176, 160, 32}, "RESET"};
    Button exit{{40, 216, 160, 32}, "EXIT"};
    Text build{{8, 264, 224, 16}, "READY / P05"};
};

UiLabView::UiLabView(NavigationView& nav) {
    add_children({&label, &baseline, &caption, &counter,
                  &increment, &reset, &exit, &build});
    increment.on_select = [this](Button&) {
        count_ = count_ == 9999 ? 0 : count_ + 1;
        refresh_counter();
    };
    reset.on_select = [this](Button&) {
        count_ = 0;
        refresh_counter();
    };
    exit.on_select = [&nav](Button&) { nav.pop(); };
}
void UiLabView::focus() { increment.focus(); }
void UiLabView::refresh_counter() {
    char digits[5] = {'0', '0', '0', '0', '\0'};
    uint16_t value = count_;
    for (int i = 3; i >= 0; --i) {
        digits[i] = static_cast<char>('0' + value % 10);
        value /= 10;
    }
    counter.set(std::string_view{digits, 4});
}
void initialize_app(NavigationView& nav) { nav.push<UiLabView>(); }
}
extern "C" {
__attribute__((section(".external_app.app_neptun_ui_lab.application_information"), used))
application_information_t _application_information_neptun_ui_lab = {
    (uint8_t*)0, ui::external_app::neptun_ui_lab::initialize_app,
    CURRENT_HEADER_VERSION, VERSION_MD5, "NEPTUN UI P05",
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v, app_location_t::UTILITIES, -1,
    {0,0,0,0}, 0
};
}
