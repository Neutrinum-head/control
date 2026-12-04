// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ui_widget.hpp"
#include "ui_navigation.hpp"
#include "profile_editor.hpp"
#include "profile_text.hpp"
#include <string>
namespace ui::external_app::neptun_indicator {
namespace pe=::neptun_indicator::profiles;
struct ProfileActions {
    void* context{};
    bool (*stopped)(void*){};
    void (*finished)(void*,bool){};
};
// Native root screen. The owner opens an Editor transaction before constructing
// this view and handles navigation/transaction cancellation on external exit.
class NativeProfile final:public View {
public:
    NativeProfile(NavigationView&,pe::Editor& editor,pe::Profile& active,ProfileActions actions,size_t initial=0);
    std::string title() const override;
    void focus() override;
private:
    void bind(Button& b,Rect r,int16_t id,const char* label);
    void dispatch(Button& b);
    void load();
    bool store();
    void status(const char* msg);
    TextEdit& entry_field();
    void entry_refresh();
    void entry_rotate(int32_t delta);
    void entry_add();
    void entry_delete();
    pe::Editor& editor_;
    pe::Profile& active_;
    ProfileActions actions_;
    size_t index_{};
    bool loaded_{},enabled_{},sound_{};
    pe::c::Mode mode_{pe::c::Mode::Manual};
    std::string profile_name_{},channel_name_{},start_{},stop_{};
    uint8_t entry_target_{},entry_char_{};
    Style field_style_{font::fixed_8x16,Color::black(),Color::white()};
    Style small_{font::fixed_5x8,Color::black(),Color::white()};
    Text profile_label_{{4,4,232,12},"Profile name"},channel_label_{{4,40,232,12},"Channel name"},
         start_label_{{4,76,232,12},"Start (Hz)"},stop_label_{{4,112,232,12},"Stop (Hz)"},
         position_{{4,151,92,12},""},message_{{4,239,232,10},""};
    TextEdit profile_field_{profile_name_,31,Point{4,18},29};
    TextEdit channel_field_{channel_name_,31,Point{4,54},29};
    TextEdit start_field_{start_,19,Point{4,90},19};
    TextEdit stop_field_{stop_,19,Point{4,126},19};
    Button prev_{},next_{},mode_button_{},enable_{},sound_button_{},apply_{},cancel_{};
    Button field_button_{},char_prev_{},char_next_{},char_delete_{},add_channel_{},remove_channel_{};
    ButtonWithEncoder char_add_{};
};
}
