// SPDX-License-Identifier: GPL-2.0-or-later
#include "native_profile.hpp"
#include "ui_receiver.hpp"
#include "ui_textentry.hpp"
namespace ui::external_app::neptun_indicator {
// Single app-owned navigation transfer implemented in native_root.cpp.
void show_owned(NavigationView& nav,View* v);
// Shared transaction completion. No use of the view after finished() pops it.
static __attribute__((noipa)) pe::Result finish_edit(pe::Editor& editor,pe::Profile& active,
                                                    ProfileActions actions,bool apply){
    if(apply){
        if(!actions.stopped||!actions.stopped(actions.context))return pe::Result::Running;
        const auto result=editor.commit(active,true);
        if(result!=pe::Result::Ok)return result;
    }else editor.cancel();
    if(actions.finished)actions.finished(actions.context,apply);
    return pe::Result::Ok;
}
static __attribute__((noipa)) void set_range(pe::Entry& item,int64_t lo,int64_t hi){
    item.settings.range.start=lo;item.settings.range.stop=hi;
}
// Compact byte descriptors, explicitly inside the external application.
struct ProfileWidgetDesc {
    uint16_t y;
    uint8_t x,w,h;
    int8_t id;
    uint8_t label;
};
__attribute__((section(".rodata.ui.external_app.neptun_indicator.profile_widgets"),used))
static constexpr ProfileWidgetDesc profile_widgets[]={
    {4,4,232,12,-1,1},
    {40,4,232,12,-1,14},
    {76,4,232,12,-1,27},
    {112,4,232,12,-1,38},
    {151,4,92,12,-1,0},
    {239,4,232,10,-1,0},
    {18,4,232,18,15,0},
    {54,4,232,18,16,0},
    {90,4,156,18,17,0},
    {126,4,156,18,18,0},
    {90,164,72,18,19,48},
    {126,164,72,18,20,48},
    {166,4,52,22,0,57},
    {166,60,52,22,1,62},
    {166,116,58,22,13,67},
    {166,178,58,22,14,71},
    {195,4,76,22,2,75},
    {195,84,72,22,3,82},
    {195,160,76,22,4,86},
    {219,4,112,18,11,90},
    {219,124,112,18,12,102},
    {274,4,112,26,5,109},
    {274,124,112,26,6,115}
};
__attribute__((section(".rodata.ui.external_app.neptun_indicator.profile_widget_labels"),used))
static const char profile_widget_labels[]=
    "\0"
    "Profile name\0"
    "Channel name\0"
    "Start (Hz)\0"
    "Stop (Hz)\0"
    "EXACT Hz\0"
    "PREV\0"
    "NEXT\0"
    "L16\0"
    "V16\0"
    "MANUAL\0"
    "OFF\0"
    "MUT\0"
    "ADD CHANNEL\0"
    "REMOVE\0"
    "APPLY\0"
    "CANCEL\0";
NativeProfile::NativeProfile(NavigationView& nav,pe::Editor& editor,pe::Profile& active,ProfileActions actions,size_t initial)
    :nav_{nav},editor_{editor},active_{active},actions_{actions},index_{initial}{
    set_style(&small_);
    static_assert(sizeof(profile_widgets)/sizeof(profile_widgets[0])==W_count,"profile layout");
    for(unsigned i=0;i<W_count;++i){
        auto& widget=widgets_[i];const auto& d=profile_widgets[i];
        const Rect rect{Coord(d.x),Coord(d.y),Coord(d.w),Coord(d.h)};
        if(d.id<0){widget.as_label();widget.set_parent_rect(rect);widget.set_text(profile_widget_labels+d.label);add_child(&widget);}
        else{bind(widget,rect,d.id,profile_widget_labels+d.label);if(d.id>=15&&d.id<=18)widget.set_style(&field_style_);}
    }
    if(const auto* draft=editor_.draft())profile_name_.assign(draft->name.text());
    load();
}
std::string NativeProfile::title() const{return "NEPTUN PROFILE";}
void NativeProfile::focus(){fields_refresh();widgets_[W_cancel].focus();}
void NativeProfile::bind(LocalButton& b,Rect r,int16_t id,const char* text){
    b.set_parent_rect(r);b.set_style(&small_);b.set_text(text);b.id=id;
    b.bind_action(this,selected);
    add_child(&b);
}
void NativeProfile::selected(void* p,LocalButton& b){static_cast<NativeProfile*>(p)->dispatch(b);}
void NativeProfile::status(const char* msg){widgets_[W_message].set(msg);}
void NativeProfile::load(){
    const auto* draft=editor_.draft();
    loaded_=draft&&index_<draft->count;
    if(loaded_){
        const auto& item=draft->entries[index_];
        channel_name_.assign(item.name.text());
        start_=pe::format_hz(item.settings.range.start).data;
        stop_=pe::format_hz(item.settings.range.stop).data;
        mode_=item.settings.mode;enabled_=item.enabled;sound_=item.settings.audio;lna_=item.lna;vga_=item.vga;
    }else{channel_name_.clear();start_.clear();stop_.clear();enabled_=sound_=false;mode_=pe::c::Mode::Manual;}
    const auto number=pe::format_hz(loaded_?int64_t(index_+1):0);
    const auto count=pe::format_hz(draft?int64_t(draft->count):0);
    std::string text=number.data;text+="/";text+=count.data;widgets_[W_position].set(text);
    widgets_[W_mode_button].set_text(mode_==pe::c::Mode::Manual?"MANUAL":mode_==pe::c::Mode::Auto?"AUTO":"GUARD");
    widgets_[W_enable].set_text(enabled_?"ON":"OFF");widgets_[W_sound_button].set_text(sound_?"SND":"MUT");
    fields_refresh();
    gain_labels();status(loaded_?"Edit then APPLY":"No channel selected");
}
bool NativeProfile::store(){
    const auto* draft=editor_.draft();
    if(!draft){status("No transaction");return false;}
    pe::Name name{};if(!name.assign(profile_name_)){status("Invalid profile name");return false;}
    if(loaded_){
        if(index_>=draft->count){status("Invalid channel");return false;}
        auto item=draft->entries[index_];
        int64_t lo=0,hi=0;
        if(!item.name.assign(channel_name_)||!pe::parse_hz(start_,lo)||!pe::parse_hz(stop_,hi)){
            status("Invalid name or Hz");return false;
        }
        item.settings.range={lo,hi};item.settings.mode=mode_;item.enabled=enabled_;item.settings.audio=sound_;item.lna=lna_;item.vga=vga_;
        if(editor_.replace(index_,item)!=pe::Result::Ok){status("Invalid channel settings");return false;}
    }
    if(editor_.rename(profile_name_)!=pe::Result::Ok){status("Invalid profile");return false;}
    return true;
}
void NativeProfile::gain_labels(){
    char l[4]={'L',char('0'+lna_/10),char('0'+lna_%10),0};
    char v[4]={'V',char('0'+vga_/10),char('0'+vga_%10),0};
    widgets_[W_lna_button].set_text(l);widgets_[W_vga_button].set_text(v);
}
void NativeProfile::keypad(uint8_t target){
    if(!loaded_||(target!=2&&target!=3))return;
    int64_t current=0;
    pe::parse_hz(target==2?start_:stop_,current);
    auto* view=new FrequencyKeypadView(nav_,current);
    view->on_changed=[this,target](rf::Frequency hz){
        if(hz<0||hz>7000000000LL)return;
        auto& field=target==2?start_:stop_;
        field=pe::format_hz(hz).data;
        fields_refresh();
    };
    show_owned(nav_,view);
}
void NativeProfile::fields_refresh(){
    widgets_[W_profile_field].set_text(profile_name_);widgets_[W_channel_field].set_text(channel_name_);
    widgets_[W_start_field].set_text(start_);widgets_[W_stop_field].set_text(stop_);
}
void NativeProfile::prompt(uint8_t target){
    if(target&&!loaded_)return;
    // SDK owns its keyboard screen; these parent strings outlive it.
    auto& field=target==0?profile_name_:target==1?channel_name_:target==2?start_:stop_;
    text_prompt(nav_,field,target<2?31u:19u,target<2?ENTER_KEYBOARD_MODE_ALPHA:ENTER_KEYBOARD_MODE_DIGITS);
}
void NativeProfile::dispatch(LocalButton& b){
    if(b.id==15||b.id==16){prompt(uint8_t(b.id-15));return;}
    if(b.id==17||b.id==18){keypad(uint8_t(b.id-15));return;}
    if(b.id==19||b.id==20){prompt(uint8_t(b.id-17));return;}
    if(b.id==6){finish_edit(editor_,active_,actions_,false);return;}
    if(b.id==5){
        if(!actions_.stopped||!actions_.stopped(actions_.context)){status("STOP required");return;}
        if(!store())return;
        if(finish_edit(editor_,active_,actions_,true)!=pe::Result::Ok)status("Commit rejected");
        return;
    }
    if(b.id==11){
        if(!store())return;
        const auto* draft=editor_.draft();
        if(!draft)return;
        uint64_t id=1;
        for(size_t i=0;i<draft->count;++i){
            if(draft->entries[i].settings.id>=id){
                if(draft->entries[i].settings.id==UINT64_MAX){status("ID exhausted");return;}
                id=draft->entries[i].settings.id+1;
            }
        }
        pe::Entry item{};
        item.name.assign("LAB");item.settings.profile_generation=draft->generation;
        item.settings.id=id;item.settings.max_age_us=1000000;
        set_range(item,99900000,100100000);item.enabled=false;
        if(editor_.append(item)!=pe::Result::Ok){status("Cannot add");return;}
        index_=draft->count-1;load();return;
    }
    if(b.id==12){
        if(!loaded_||editor_.remove(index_)!=pe::Result::Ok){status("Cannot remove");return;}
        const auto* draft=editor_.draft();
        if(draft&&index_>=draft->count)index_=draft->count?draft->count-1:0;
        load();return;
    }
    if(!loaded_)return;
    if(b.id==13){lna_=lna_==40?0:lna_+8;gain_labels();return;}
    if(b.id==14){vga_=vga_==62?0:vga_+2;gain_labels();return;}
    if(b.id==0||b.id==1){
        if(!store())return;
        const auto* draft=editor_.draft();
        if(!draft||!draft->count)return;
        if(b.id==0&&index_>0)--index_;
        if(b.id==1&&index_+1<draft->count)++index_;
        load();return;
    }
    if(b.id==2){
        mode_=mode_==pe::c::Mode::Manual?pe::c::Mode::Auto:mode_==pe::c::Mode::Auto?pe::c::Mode::Guard:pe::c::Mode::Manual;
        widgets_[W_mode_button].set_text(mode_==pe::c::Mode::Manual?"MANUAL":mode_==pe::c::Mode::Auto?"AUTO":"GUARD");
    }else if(b.id==3){enabled_=!enabled_;widgets_[W_enable].set_text(enabled_?"ON":"OFF");}
    else if(b.id==4){sound_=!sound_;widgets_[W_sound_button].set_text(sound_?"SND":"MUT");}
}
}
