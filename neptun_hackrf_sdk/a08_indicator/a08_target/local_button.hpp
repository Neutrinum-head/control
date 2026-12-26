// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ui_widget.hpp"
#include "ui_painter.hpp"
#include <string>
#include <string_view>
namespace ui::external_app::neptun_indicator {
// Native focus/navigation events; all callback and label storage is app-owned.
class LocalButton final:public Widget {
public:
    using Select=void(*)(void*,LocalButton&);
    using Rotate=void(*)(void*,LocalButton&,int32_t);
    LocalButton();
    void set_focusable(bool enabled);
    void set(std::string_view s){set_text(s);}
    void as_label();
    void bind_action(void* owner,Select select,Rotate rotate=nullptr);
    void set_text(std::string_view s);
    void set_text(const char* s);
#if !defined(NEPTUN_RF_CAL_ROLE)
    enum Tint:uint8_t { Default,Cyan,Yellow,Green,Red,Gray };
    void set_tinted_text(const char* s,Tint ink);
#endif
    void paint(Painter& p) override;
    bool on_key(const KeyEvent key) override;
    bool on_keyboard(const KeyboardEvent key) override;
    bool on_encoder(const EncoderEvent delta) override;
    bool on_touch(const TouchEvent event) override;
    void on_focus() override;
    void on_blur() override;
    void on_hide() override;
private:
    bool invoke();
    void* owner_{};
    Select select_{};
    Rotate rotate_{};
    char label_[48]{};
#if !defined(NEPTUN_RF_CAL_ROLE)
    Tint tint_{};
#endif
    uint8_t length_{};
    bool tracking_{},armed_{},enabled_{true},label_only_{};
};
// One native placement path for both app-owned screens.
#if defined(NEPTUN_RF_CAL_ROLE)
class LocalRoot:public View {
#if !defined(NEPTUN_RF_CAL_ROLE)
public:
    std::string title() const override;
#endif
protected:
    LocalRoot();
#if defined(NEPTUN_RF_CAL_ROLE)
    static std::string app_title();
#endif
    void place(Widget&,Rect,const Style&);
    void place_button(LocalButton&,Rect,int16_t,const Style&,void*,LocalButton::Select,LocalButton::Rotate=nullptr);
};
#else
std::string title_value();
void place(View&,Widget&,Rect,const Style&);
void place_button(View&,LocalButton&,Rect,int16_t,const Style&,void*,LocalButton::Select,LocalButton::Rotate=nullptr);
#endif
}
