// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ui_widget.hpp"
#include "ui_painter.hpp"
#include "target_model.hpp"
#include "local_button.hpp"
#include <string_view>

namespace ui::external_app::neptun_indicator {
namespace model=neptun_indicator::screen;
namespace geom=neptun_indicator::layout;
namespace cr=neptun_indicator::channel_readout;
inline __attribute__((noipa)) void bank_prefix(char* line,unsigned bank){
    const unsigned n=bank+1;
    line[0]='P';line[1]=char(n==10?'1':'0');line[2]=char(n==10?'0':'0'+n);line[3]=' ';
}
enum class Command:uint8_t { Select, Enable, Audio, Run, Settings, Profiles, Page, BankNext, BankPrev, AutoGain, FixedGain };
struct Actions {
    void* context{};
    void (*request)(void*,Command,unsigned){};
};
// Controller owns resources and authoritative state. This component sends
// requests only, and renders acknowledged values without a synthetic fallback.
class Meter final:public Widget {
public:
    Meter():Widget(Rect{0,0,0,0}){}
    void present(const cr::Record& v,uint16_t rails=0,uint16_t peaks=0);
    void paint(Painter& p) override;
#if defined(NEPTUN_RF_CAL_ROLE)
    void present_raw(int16_t db10);
#endif
private:
    neptun_indicator::meter_render::Frame desired_{},painted_{};
    bool paint_valid_{};
    void on_show() override {paint_valid_=false;}
};
class NativeView:public LocalRoot {
public:
    explicit NativeView(Actions actions);
    std::string title() const override;
    void focus() override;
    void set_profile(std::string_view name,bool running,unsigned bank=10);
#if defined(NEPTUN_RF_CAL_ROLE)
    Meter& cal_meter(){return rows_[0].meter;}
    LocalButton& cal_control(){return footer_[0];}
    LocalButton& cal_usb_control(){return footer_[1];}
    LocalButton& cal_link_control(){return footer_[2];}
    LocalButton& cal_import_control(){return rows_[1].name;}
    LocalButton& cal_rollback_control(){return rows_[1].audio;}
    LocalButton& cal_gain_control(){return rows_[1].enable;}
    LocalButton& cal_field_control(){return rows_[0].audio;}
    LocalButton& cal_full_control(){return rows_[0].enable;}
    LocalButton& cal_status(){return profile_;}
    void cal_context(std::string_view text){rows_[0].name.set_text(text);}
    void cal_info(std::string_view text){rows_[0].frequency.set_text(text);}
    void cal_hint(std::string_view text){rows_[1].frequency.set_text(text);}
#endif
    void present_metadata(unsigned slot,std::string_view name,std::string_view range,bool enabled,bool audio,bool automatic=false);
    void clear(unsigned slot);
    void update_meter(unsigned slot,const cr::Record& record,uint16_t rails,uint16_t peaks){
        rows_[slot].meter.present(record,rails,peaks);
    }
private:
    struct Row {
        Row() {}
        LocalButton name,audio,enable,frequency;
        void set_initialized(bool value);
        Meter meter{};
        bool initialized{};
    };
    void bind(LocalButton& button,geom::Region r,int16_t id,bool heading=false,LocalButton::Rotate rotate=nullptr);
    void dispatch(LocalButton& button);
    static void selected(void* owner,LocalButton& button);
    static void bank_rotated(void*,LocalButton&,int32_t);
    Actions actions_{};
    Style small_{font::fixed_5x8,Color::black(),Color::white()};
    Style heading_{font::fixed_5x8,Color::black(),Color::cyan()};
    LocalButton profile_;
    Row rows_[geom::visible_rows];
    LocalButton footer_[3];
    LocalButton& run_button(){return footer_[0];}
    bool running_{};
    uint8_t bank_{};
};
}
