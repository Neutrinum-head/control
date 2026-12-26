// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ui_widget.hpp"
#include "ui_painter.hpp"
#include "target_model.hpp"
#include "local_button.hpp"
#include <string_view>
#if !defined(NEPTUN_RF_CAL_ROLE)
#include "../../ui_common/neptun_dark_palette.hpp"
#endif

namespace ui::external_app::neptun_indicator {
namespace model=neptun_indicator::screen;
namespace geom=neptun_indicator::layout;
namespace cr=neptun_indicator::channel_readout;
inline __attribute__((noipa)) void bank_prefix(char* line,unsigned bank){
    const unsigned n=bank+1;
    line[0]='P';line[1]=char(n==10?'1':'0');line[2]=char(n==10?'0':'0'+n);line[3]=' ';
}
enum class Command:uint8_t { Select, Enable, Audio, Run, Settings, Profiles, Page, BankNext, BankPrev, AutoGain, FixedGain, GuardUp, GuardDown };
struct Actions {
    void* context{};
    void (*request)(void*,Command,unsigned){};
};
// Controller owns resources and authoritative state. This component sends
// requests only, and renders acknowledged values without a synthetic fallback.
#if defined(NEPTUN_RF_CAL_ROLE)
using MeterPeaks=uint16_t;
#else
using MeterPeaks=uint32_t;
#endif
class Meter final:public Widget {
public:
    Meter():Widget(Rect{0,0,0,0}){}
    void present(const cr::Record& v,uint16_t rails=0,MeterPeaks peaks=0,uint8_t guard=0);
    void paint(Painter& p) override;
#if !defined(NEPTUN_RF_CAL_ROLE)
    void reference(bool valid,bool invalidate);
#endif
private:
    neptun_indicator::meter_render::Frame desired_{},painted_{};
    bool paint_valid_{};
#if !defined(NEPTUN_RF_CAL_ROLE)
    uint8_t reference_[2]{255,0}; // 255 means absolute view
#endif
    void on_show() override {paint_valid_=false;}
};
class NativeView:public LocalRoot {
public:
    explicit NativeView(Actions actions);
#if defined(NEPTUN_RF_CAL_ROLE)
    std::string title() const override;
#endif
    void focus() override;
    void set_profile(std::string_view name,bool running,unsigned bank=10);
#if defined(NEPTUN_RF_CAL_ROLE)
    Meter& cal_meter(){return rows_[0].meter;}
    LocalButton& cal_control(){return footer_[0];}
    LocalButton& cal_status(){return profile_;}
    void cal_context(std::string_view text){rows_[0].name.set_text(text);}
#endif
#if defined(NEPTUN_RF_CAL_ROLE)
    void present_metadata(unsigned slot,std::string_view name,std::string_view range,bool enabled,bool audio,bool automatic=false,uint8_t guard=0);
#else
    void present_metadata(unsigned slot,std::string_view name,std::string_view range,bool enabled,bool audio,bool automatic=false,uint8_t guard=0,bool initialized=true);
#endif
    void clear(unsigned slot);
#if !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((noipa)) void reference(unsigned slot,bool valid,bool invalidate=false){
        if(slot<geom::visible_rows)rows_[slot].meter.reference(valid,invalidate);
    }
#endif
    void update_meter(unsigned slot,const cr::Record& record,uint16_t rails,MeterPeaks peaks,uint8_t guard=0){
        rows_[slot].meter.present(record,rails,peaks,guard);
    }
private:
    struct Row {
        Row() {}
        LocalButton name,audio,enable,frequency;
        void set_initialized(bool value);
        Meter meter{};
        bool initialized{};
    };
    void bind(LocalButton& button,geom::Region r,int16_t id,LocalButton::Rotate rotate=nullptr);
    void dispatch(LocalButton& button);
    static void selected(void* owner,LocalButton& button);
    static void bank_rotated(void*,LocalButton&,int32_t);
    Actions actions_{};
#if defined(NEPTUN_RF_CAL_ROLE)
    Style small_{font::fixed_5x8,Color::black(),Color::white()};
    Style heading_{font::fixed_5x8,Color::black(),Color::cyan()};
#else
    Style small_{font::fixed_5x8,Color{::neptun::ui_common::dark::background},Color{::neptun::ui_common::dark::primary}};
#endif
    LocalButton profile_;
    Row rows_[geom::visible_rows];
    LocalButton footer_[3];
    LocalButton& run_button(){return footer_[0];}
    bool running_{};
    uint8_t bank_{};
};
}
