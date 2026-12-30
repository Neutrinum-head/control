// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ui_widget.hpp"
#include "ui_navigation.hpp"
#include "target_model.hpp"
#include "local_button.hpp"
#include <string>
namespace ui::external_app::neptun_indicator {
namespace pe=neptun_indicator::profiles;
struct ProfileActions {
    void* context{};
    bool (*stopped)(void*){};
    void (*finished)(void*,bool){};
};
// Native root screen. The owner opens an Editor transaction before constructing
// this view and handles navigation/transaction cancellation on external exit.
#if defined(NEPTUN_RF_CAL_ROLE)
class NativeProfile final:public LocalRoot {
#else
class NativeProfile final:public View {
#endif
public:
    NativeProfile(NavigationView&,pe::Editor& editor,pe::Profile& active,ProfileActions actions,size_t initial=0);
    std::string title() const override;
    void focus() override;
private:
    void bind(LocalButton& b,Rect r,int16_t id,const char* label);
    void dispatch(LocalButton& b);
    static void selected(void*,LocalButton&);
    void load();
    void keypad(uint8_t target);
    bool store();
    void status(const char* msg);
    void fields_refresh();
    void prompt(uint8_t target);
    NavigationView& nav_;
    pe::Editor& editor_;
    pe::Profile& active_;
    ProfileActions actions_;
    size_t index_{};
    bool loaded_{},enabled_{},sound_{};
    pe::c::Mode mode_{pe::c::Mode::Manual};
    std::string profile_name_{},channel_name_{},start_{},stop_{};
    Style field_style_{font::fixed_5x8,Color::black(),Color::cyan()};
    Style small_{font::fixed_5x8,Color::black(),Color::white()};
    enum : unsigned {W_profile_label,W_channel_label,W_start_label,W_stop_label,W_position,W_message,W_profile_field,W_channel_field,W_start_field,W_stop_field,W_exact_start,W_exact_stop,W_prev,W_next,W_defaults,W_mode_button,W_enable,W_sound_button,W_add_channel,W_remove_channel,W_apply,W_cancel,W_count};
    LocalButton widgets_[W_count];
};
}
