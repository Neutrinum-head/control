// SPDX-License-Identifier: GPL-2.0-or-later
#include "local_button.hpp"
#include <cstring>
#if !defined(NEPTUN_RF_CAL_ROLE)
#include "indicator_dark_ink.hpp"
#endif
namespace ui::external_app::neptun_indicator {
#if defined(NEPTUN_RF_CAL_ROLE)
LocalRoot::LocalRoot():View(){}
__attribute__((noipa)) std::string LocalRoot::app_title(){
#else
__attribute__((noipa)) std::string title_value(){
#endif
    std::string value;
#if defined(NEPTUN_RF_CAL_ROLE)
    value.assign("n-RF-CAL",8);
#else
    value.assign("n-INDICATOR",11);
#endif
    return value;
}
__attribute__((noipa)) LocalButton::LocalButton():Widget(Rect{0,0,0,0}){
    set_focusable(true);
}
#if defined(NEPTUN_RF_CAL_ROLE)
__attribute__((noipa)) void LocalRoot::place(Widget& w,Rect r,const Style& s){
    w.set_parent_rect(r);w.set_style(&s);add_child(&w);
}
__attribute__((noipa)) void LocalRoot::place_button(LocalButton& b,Rect r,int16_t id,const Style& s,void* owner,LocalButton::Select select,LocalButton::Rotate rotate){
    b.id=id;b.bind_action(owner,select,rotate);place(b,r,s);
}
#else
__attribute__((noipa)) void place(View& owner,Widget& w,Rect r,const Style& s){
    w.set_parent_rect(r);w.set_style(&s);owner.add_child(&w);
}
__attribute__((noipa)) void place_button(View& self,LocalButton& b,Rect r,int16_t id,const Style& s,void* owner,LocalButton::Select select,LocalButton::Rotate rotate){
    b.id=id;b.bind_action(owner,select,rotate);place(self,b,r,s);
}
#endif
__attribute__((noipa)) void LocalButton::set_focusable(bool enabled){
    enabled_=enabled;Widget::set_focusable(enabled);if(!enabled)tracking_=armed_=false;
}
__attribute__((noipa)) void LocalButton::as_label(){label_only_=true;set_focusable(false);}
__attribute__((noipa)) void LocalButton::bind_action(void* owner,Select select,Rotate rotate){
    owner_=owner;select_=select;rotate_=rotate;
}
__attribute__((noipa)) void LocalButton::set_text(const char* s){
#if defined(NEPTUN_RF_CAL_ROLE)
    set_text(std::string_view{s,std::strlen(s)});
#else
    size_t n=0;
    while(n<sizeof(label_)-1&&s[n])++n;
    set_text(std::string_view{s,n});
#endif
}
__attribute__((noipa)) void LocalButton::set_text(std::string_view s){
    const size_t n=s.size()<sizeof(label_)-1?s.size():sizeof(label_)-1;
#if defined(NEPTUN_RF_CAL_ROLE)
    if(length_==n&&(!n||std::memcmp(label_,s.data(),n)==0))return;
    if(n)std::memcpy(label_,s.data(),n);
    label_[n]=0;length_=uint8_t(n);set_dirty();
#else
    size_t i=0;
    if(length_==n){
        while(i<n&&label_[i]==s[i])++i;
        if(i==n)return;
    }
    for(;i<n;++i)label_[i]=s[i];
    label_[n]=0;length_=uint8_t(n);set_dirty();
#endif
}
#if !defined(NEPTUN_RF_CAL_ROLE)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.caption_inks"),used))
static constexpr uint16_t caption_inks[]={0,::neptun::ui_common::dark::accent,::neptun::ui_common::dark::time,
    ::neptun::ui_common::dark::success,::neptun::ui_common::dark::danger,::neptun::ui_common::dark::muted};
__attribute__((noipa)) void LocalButton::set_tinted_text(const char* s,Tint ink){
    // Different tint forces the existing serialized text setter to dirty;
    // it replaces this impossible length before returning (cap is 47).
    if(tint_!=ink){tint_=ink;length_=UINT8_MAX;}
    set_text(s);
}
#endif
void LocalButton::paint(Painter& p){
    const auto r=screen_rect();
    const bool selected=enabled_&&(has_focus()||armed_);
    const auto& base=style();
#if defined(NEPTUN_RF_CAL_ROLE)
    const Color bg=selected?base.foreground:label_only_?base.background:Color::RGB(0x202020);
    const Color fg=selected?Color::black():base.foreground;
#else
    const auto ink=::neptun::ui_common::indicator_ink(enabled_,selected,id==22,base.foreground.v);
    const uint16_t caption=caption_inks[tint_];
    const Color bg{ink.bg},fg{caption?caption:ink.fg};
#endif
    p.fill_rectangle(r,bg);
    const unsigned fit=unsigned(r.width())/5u;
    const unsigned n=length_<fit?length_:fit;
    if(!n)return;
    const Style s{font::fixed_5x8,bg,fg};
    p.draw_string(Point{Coord(r.left()+(label_only_?0:(r.width()-5*n)/2)),Coord(r.top()+(r.height()-8)/2)},s,std::string_view(label_,n));
}
__attribute__((noipa)) bool LocalButton::invoke(){
    if(!select_||!enabled_)return false;
    auto fn=select_;auto* owner=owner_;
    fn(owner,*this);return true;
}
bool LocalButton::on_key(const KeyEvent key){
    return key==KeyEvent::Select&&invoke();
}
bool LocalButton::on_keyboard(const KeyboardEvent key){
    return (key==32||key==10)&&invoke();
}
bool LocalButton::on_encoder(const EncoderEvent delta){
    if(!rotate_||!enabled_)return false;
    if(delta){auto fn=rotate_;auto* owner=owner_;fn(owner,*this,delta);}
    return true;
}
bool LocalButton::on_touch(const TouchEvent e){
    if(!enabled_)return false;
    if(e.type==TouchEvent::Type::End){
        if(!tracking_)return false;
        const bool fire=armed_;tracking_=armed_=false;set_dirty();
        if(fire)invoke();
        return true;
    }
    const auto r=screen_rect();
    const int x=e.point.x()-r.left(),y=e.point.y()-r.top();
    const bool inside=x>=0&&y>=0&&x<r.width()&&y<r.height();
    if(e.type==TouchEvent::Type::Start){
        if(!inside)return false;
        tracking_=armed_=true;focus();set_dirty();return true;
    }
    if(!tracking_)return false;
    if(armed_!=inside){armed_=inside;set_dirty();}
    return true;
}
void LocalButton::on_focus(){set_dirty();}
void LocalButton::on_blur(){tracking_=armed_=false;set_dirty();}
void LocalButton::on_hide(){tracking_=armed_=false;set_dirty();}
}
