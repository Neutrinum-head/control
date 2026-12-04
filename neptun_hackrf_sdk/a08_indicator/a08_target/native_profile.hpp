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
class NativeProfile final:public LocalRoot {
public:
    NativeProfile(NavigationView&,pe::Editor& editor,pe::Profile& active,ProfileActions actions,size_t initial=0);
    std::string title() const override;
    void focus() override;
private:
    void bind(LocalButton& b,Rect r,int16_t id,const char* label);
    void dispatch(LocalButton& b);
    static void selected(void*,LocalButton&);
    static void field_selected(void*,LocalButton&);
    static void field_rotated(void*,LocalButton&,int32_t);
    static void character_selected(void*,LocalButton&);
    static void character_rotated(void*,LocalButton&,int32_t);
    void load();
    void gain_labels();
    void keypad(uint8_t target);
    bool store();
    void status(const char* msg);
    std::string& entry_field();
    void bind_field(LocalButton& b,uint8_t target);
    void choose_field(uint8_t target);
    void fields_refresh();
    void entry_refresh();
    void entry_rotate(int32_t delta);
    void entry_add();
    void entry_delete();
    NavigationView& nav_;
    pe::Editor& editor_;
    pe::Profile& active_;
    ProfileActions actions_;
    size_t index_{};
    bool loaded_{},enabled_{},sound_{};
    pe::c::Mode mode_{pe::c::Mode::Manual};
    std::string profile_name_{},channel_name_{},start_{},stop_{};
    uint8_t lna_{16},vga_{16};
    uint8_t entry_target_{},entry_char_{};
    size_t cursor_{};
    Style field_style_{font::fixed_5x8,Color::black(),Color::cyan()};
    Style small_{font::fixed_5x8,Color::black(),Color::white()};
    LocalButton profile_label_{{4,4,232,12},"Profile name"},channel_label_{{4,40,232,12},"Channel name"},
         start_label_{{4,76,232,12},"Start (Hz)"},stop_label_{{4,112,232,12},"Stop (Hz)"},
         position_{{4,151,92,12},""},message_{{4,239,232,10},""};
    LocalButton profile_field_{{4,18,232,18},""},channel_field_{{4,54,232,18},""},
                      start_field_{{4,90,232,18},""},stop_field_{{4,126,232,18},""};
    LocalButton prev_{{0,0,0,0},""},next_{{0,0,0,0},""},mode_button_{{0,0,0,0},""},enable_{{0,0,0,0},""},sound_button_{{0,0,0,0},""},apply_{{0,0,0,0},""},cancel_{{0,0,0,0},""};
    LocalButton field_button_{{0,0,0,0},""},char_prev_{{0,0,0,0},""},char_next_{{0,0,0,0},""},char_delete_{{0,0,0,0},""},add_channel_{{0,0,0,0},""},remove_channel_{{0,0,0,0},""};
    LocalButton lna_button_{{0,0,0,0},""},vga_button_{{0,0,0,0},""};
    LocalButton char_add_{{0,0,0,0},""};
};
}
