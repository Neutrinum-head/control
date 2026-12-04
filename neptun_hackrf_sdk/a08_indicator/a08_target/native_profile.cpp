// SPDX-License-Identifier: GPL-2.0-or-later
#include "native_profile.hpp"
namespace ui::external_app::neptun_indicator {
NativeProfile::NativeProfile(pe::Editor& editor,pe::Profile& active,ProfileActions actions)
    :editor_{editor},active_{active},actions_{actions}{
    set_style(&small_);
    add_children({&profile_label_,&channel_label_,&start_label_,&stop_label_,&position_,&message_,
                  &profile_field_,&channel_field_,&start_field_,&stop_field_});
    bind(prev_,{4,166,72,22},0,"PREV");
    bind(next_,{82,166,72,22},1,"NEXT");
    bind(mode_button_,{4,195,76,22},2,"MANUAL");
    bind(enable_,{84,195,72,22},3,"OFF");
    bind(sound_button_,{160,195,76,22},4,"MUT");
    bind(apply_,{4,274,112,26},5,"APPLY");
    bind(cancel_,{124,274,112,26},6,"CANCEL");
    if(const auto* draft=editor_.draft())profile_name_.assign(draft->name.text());
    load();
}
std::string NativeProfile::title() const{return "NEPTUN PROFILE";}
void NativeProfile::focus(){cancel_.focus();}
void NativeProfile::bind(Button& b,Rect r,int16_t id,const char* text){
    b.set_parent_rect(r);b.set_style(&small_);b.set_text(text);b.id=id;
    b.on_select=[this](Button& button){dispatch(button);};
    add_child(&b);
}
void NativeProfile::status(const char* msg){message_.set(msg);}
void NativeProfile::load(){
    const auto* draft=editor_.draft();
    loaded_=draft&&index_<draft->count;
    if(loaded_){
        const auto& item=draft->entries[index_];
        channel_name_.assign(item.name.text());
        start_=pe::format_hz(item.settings.range.start).data;
        stop_=pe::format_hz(item.settings.range.stop).data;
        mode_=item.settings.mode;enabled_=item.enabled;sound_=item.settings.audio;
    }else{channel_name_.clear();start_.clear();stop_.clear();enabled_=sound_=false;mode_=pe::c::Mode::Manual;}
    const auto number=pe::format_hz(loaded_?int64_t(index_+1):0);
    const auto count=pe::format_hz(draft?int64_t(draft->count):0);
    std::string text=number.data;text+="/";text+=count.data;position_.set(text);
    mode_button_.set_text(mode_==pe::c::Mode::Manual?"MANUAL":mode_==pe::c::Mode::Auto?"AUTO":"GUARD");
    enable_.set_text(enabled_?"ON":"OFF");sound_button_.set_text(sound_?"SND":"MUT");
    profile_field_.set_cursor(0);channel_field_.set_cursor(0);start_field_.set_cursor(0);stop_field_.set_cursor(0);
    profile_field_.set_dirty();channel_field_.set_dirty();start_field_.set_dirty();stop_field_.set_dirty();
    status(loaded_?"Edit then APPLY":"No channel selected");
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
        item.settings.range={lo,hi};item.settings.mode=mode_;item.enabled=enabled_;item.settings.audio=sound_;
        if(editor_.replace(index_,item)!=pe::Result::Ok){status("Invalid channel settings");return false;}
    }
    if(editor_.rename(profile_name_)!=pe::Result::Ok){status("Invalid profile");return false;}
    return true;
}
void NativeProfile::dispatch(Button& b){
    if(b.id==6){editor_.cancel();if(actions_.finished)actions_.finished(actions_.context,false);return;}
    if(b.id==5){
        if(!actions_.stopped||!actions_.stopped(actions_.context)){status("STOP required");return;}
        if(!store())return;
        if(editor_.commit(active_,true)!=pe::Result::Ok){status("Commit rejected");return;}
        status("Applied");if(actions_.finished)actions_.finished(actions_.context,true);return;
    }
    if(!loaded_)return;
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
        mode_button_.set_text(mode_==pe::c::Mode::Manual?"MANUAL":mode_==pe::c::Mode::Auto?"AUTO":"GUARD");
    }else if(b.id==3){enabled_=!enabled_;enable_.set_text(enabled_?"ON":"OFF");}
    else if(b.id==4){sound_=!sound_;sound_button_.set_text(sound_?"SND":"MUT");}
}
}
