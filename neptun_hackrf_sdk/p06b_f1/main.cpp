// SPDX-License-Identifier: GPL-2.0-or-later
// NEPTUN SDK P06-B-F1: graphics primitives; use baseline screen_rect geometry.
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_painter.hpp"
#include "ui_navigation.hpp"
#include "external_app.hpp"

namespace ui::external_app::neptun_ui_lab {
static_assert(Color::red().v == 0xf800);
static_assert(Color::green().v == 0x07e0);
static_assert(Color::blue().v == 0x001f);
static_assert(Color::white().v == 0xffff);
static_assert(Color::black().v == 0);

class GraphicsLabView final : public View {
public:
    explicit GraphicsLabView(NavigationView& nav);
    std::string title() const override { return "GRAPHICS P06B-F1"; }
    void focus() override;
    void paint(Painter& painter) override;
private:
    void advance();
    void pixel(Painter& painter, Point origin, int x, int y);
    void circle(Painter& painter, Point origin);
    unsigned phase_{0};
    Rectangle sample{{8, 217, 96, 20}, Color::red()};
    Text state{{112, 219, 120, 16}, "STEP 0"};
    Button next{{8, 247, 108, 30}, "NEXT TEST"};
    Button exit{{124, 247, 108, 30}, "EXIT"};
    Text build{{8, 280, 224, 16}, "READY / P06B-F1"};
};

GraphicsLabView::GraphicsLabView(NavigationView& nav) {
    add_children({&sample, &state, &next, &exit, &build});
    next.on_select = [this](Button&) { advance(); };
    exit.on_select = [&nav](Button&) { nav.pop(); };
}
void GraphicsLabView::focus() { next.focus(); }
void GraphicsLabView::advance() {
    phase_ = (phase_ + 1) & 3u;
    Color c = Color::red();
    if (phase_ == 1) c = Color::green();
    else if (phase_ == 2) c = Color::blue();
    else if (phase_ == 3) c = Color::white();
    sample.set_color(c);
    char label[] = "STEP 0";
    label[5] = static_cast<char>('0' + phase_);
    state.set(std::string_view{label, 6});
    // Only the two child widgets are invalidated; no parent set_dirty().
}
void GraphicsLabView::pixel(Painter& painter, Point origin, int x, int y) {
    painter.fill_rectangle({origin + Point{x,y}, {1,1}}, Color::white());
}
void GraphicsLabView::circle(Painter& painter, Point origin) {
    // Midpoint circle. Fixed centre and radius, entirely inside the view.
    int x = 20, y = 0, e = 1 - x;
    while (x >= y) {
        pixel(painter, origin, 180+x, 92+y);
        pixel(painter, origin, 180-x, 92+y);
        pixel(painter, origin, 180+x, 92-y);
        pixel(painter, origin, 180-x, 92-y);
        pixel(painter, origin, 180+y, 92+x);
        pixel(painter, origin, 180-y, 92+x);
        pixel(painter, origin, 180+y, 92-x);
        pixel(painter, origin, 180-y, 92-x);
        ++y;
        if (e < 0) e += 2*y + 1;
        else { --x; e += 2*(y-x) + 1; }
    }
}
void GraphicsLabView::paint(Painter& painter) {
    const auto bounds = screen_rect();
    const auto o = bounds.location();
    if (bounds.width() < 240 || bounds.height() < 296) {
        View::paint(painter);
        return;
    }
    const Color black = Color::black(), white = Color::white();
    const Style normal{style().font, black, white};
    const auto at = [o](int x,int y) { return o + Point{x,y}; };
    painter.fill_rectangle(bounds, black);
    painter.draw_string(at(8,4), normal, "RGB565 COLOR TEST");
    painter.fill_rectangle({at(8,24),{28,24}}, Color::red());
    painter.fill_rectangle({at(36,24),{28,24}}, Color::green());
    painter.fill_rectangle({at(64,24),{28,24}}, Color::blue());
    painter.fill_rectangle({at(92,24),{28,24}}, Color::cyan());
    painter.fill_rectangle({at(120,24),{28,24}}, Color::magenta());
    painter.fill_rectangle({at(148,24),{28,24}}, Color::yellow());
    painter.fill_rectangle({at(176,24),{28,24}}, white);
    painter.fill_rectangle({at(204,24),{28,24}}, Color::grey());
    painter.draw_string(at(8,52), normal, "PRIMITIVES");
    painter.draw_rectangle({at(8,72),{56,42}}, white);
    painter.fill_rectangle({at(76,72),{56,42}}, Color::cyan());
    circle(painter,o);
    painter.draw_hline(at(8,120),224,white);
    painter.draw_vline(at(120,120),20,white);
    // Two 45-degree diagonal lines, one-pixel samples with bounded coordinates.
    for (int i=0; i<20; ++i) {
        pixel(painter,o,24+i,122+i);
        pixel(painter,o,64+i,141-i);
    }
    painter.draw_string(at(8,146), normal, "FONT / ZOOM");
    painter.draw_string(at(8,164), normal, "ABC abc 0123456789");
    painter.draw_char(at(8,182), normal, 'A', 2);
    painter.draw_char(at(32,182), normal, '9', 2);
    painter.draw_string(at(64,190), normal, "2X");
    // All static drawings stop before the child sample area at y=217.
}
void initialize_app(NavigationView& nav) { nav.push<GraphicsLabView>(); }
}

extern "C" {
__attribute__((section(".external_app.app_neptun_ui_lab.application_information"), used))
application_information_t _application_information_neptun_ui_lab = {
    (uint8_t*)0, ui::external_app::neptun_ui_lab::initialize_app,
    CURRENT_HEADER_VERSION, VERSION_MD5, "NEPTUN P06B-F1",
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v, app_location_t::UTILITIES, -1,
    {0,0,0,0}, 0
};
}
