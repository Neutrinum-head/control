// SPDX-License-Identifier: GPL-2.0-or-later
#include "native_profile.hpp"
#include "ui_receiver.hpp"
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
__attribute__((section(".rodata.ui.external_app.neptun_indicator.default_entry"),used))
static const pe::Entry default_entry_value{};
static __attribute__((noipa)) const pe::Entry& default_entry(){return default_entry_value;}
static __attribute__((noipa)) void set_range(pe::Entry& item,int64_t lo,int64_t hi){
    item.settings.range.start=lo;item.settings.range.stop=hi;
}
NativeProfile::NativeProfile(NavigationView& nav,pe::Editor& editor,pe::Profile& active,ProfileActions actions,size_t initial)
    :nav_{nav},editor_{editor},active_{active},actions_{actions},index_{initial}{
    set_style(&small_);
    profile_label_.as_label();channel_label_.as_label();start_label_.as_label();stop_label_.as_label();position_.as_label();message_.as_label();
    bind_field(profile_field_,0);bind_field(channel_field_,1);
    bind_field(start_field_,2);bind_field(stop_field_,3);
    add_children({&profile_label_,&channel_label_,&start_label_,&stop_label_,&position_,&message_,
                  &profile_field_,&channel_field_,&start_field_,&stop_field_});
    bind(prev_,{4,166,52,22},0,"PREV");
    bind(next_,{60,166,52,22},1,"NEXT");
    bind(lna_button_,{116,166,58,22},13,"L16");
    bind(vga_button_,{178,166,58,22},14,"V16");
    bind(mode_button_,{4,195,76,22},2,"MANUAL");
    bind(enable_,{84,195,72,22},3,"OFF");
    bind(sound_button_,{160,195,76,22},4,"MUT");
    bind(add_channel_,{4,219,112,18},11,"ADD CHANNEL");
    bind(remove_channel_,{124,219,112,18},12,"REMOVE");
    bind(field_button_,{100,147,136,17},7,"FIELD");
    bind(char_prev_,{4,250,40,21},8,"-");
    bind(char_next_,{148,250,36,21},9,"+");
    bind(char_delete_,{188,250,48,21},10,"DEL");
    char_add_.set_parent_rect({48,250,96,21});char_add_.set_style(&small_);
    char_add_.bind_action(this,character_selected,character_rotated);
    add_child(&char_add_);
    bind(apply_,{4,274,112,26},5,"APPLY");
    bind(cancel_,{124,274,112,26},6,"CANCEL");
    if(const auto* draft=editor_.draft())profile_name_.assign(draft->name.text());
    load();
}
std::string NativeProfile::title() const{return "NEPTUN PROFILE";}
void NativeProfile::focus(){cancel_.focus();}
void NativeProfile::bind(LocalButton& b,Rect r,int16_t id,const char* text){
    b.set_parent_rect(r);b.set_style(&small_);b.set_text(text);b.id=id;
    b.bind_action(this,selected);
    add_child(&b);
}
void NativeProfile::selected(void* p,LocalButton& b){static_cast<NativeProfile*>(p)->dispatch(b);}
void NativeProfile::character_selected(void* p,LocalButton&){static_cast<NativeProfile*>(p)->entry_add();}
void NativeProfile::character_rotated(void* p,LocalButton&,int32_t d){static_cast<NativeProfile*>(p)->entry_rotate(d);}
void NativeProfile::status(const char* msg){message_.set(msg);}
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
    std::string text=number.data;text+="/";text+=count.data;position_.set(text);
    mode_button_.set_text(mode_==pe::c::Mode::Manual?"MANUAL":mode_==pe::c::Mode::Auto?"AUTO":"GUARD");
    enable_.set_text(enabled_?"ON":"OFF");sound_button_.set_text(sound_?"SND":"MUT");
    if(!loaded_)entry_target_=0;
    cursor_=entry_field().size();entry_char_=0;entry_refresh();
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
std::string& NativeProfile::entry_field(){
    if(entry_target_==1)return channel_name_;
    if(entry_target_==2)return start_;
    if(entry_target_==3)return stop_;
    return profile_name_;
}
void NativeProfile::bind_field(LocalButton& b,uint8_t target){
    b.set_style(&field_style_);b.id=target;
    b.bind_action(this,field_selected,field_rotated);
}
void NativeProfile::field_selected(void* p,LocalButton& b){
    auto& self=*static_cast<NativeProfile*>(p);
    if(b.id==2||b.id==3){self.keypad(uint8_t(b.id));return;}
    self.choose_field(uint8_t(b.id));
}
void NativeProfile::field_rotated(void* p,LocalButton& b,int32_t d){
    auto& self=*static_cast<NativeProfile*>(p);
    const auto target=uint8_t(b.id);
    if(target&&!self.loaded_)return;
    if(self.entry_target_!=target)self.choose_field(target);
    self.cursor_=neptun_indicator::draft_input::move(self.cursor_,self.entry_field().size(),d);
    self.fields_refresh();
}
void NativeProfile::gain_labels(){
    char l[4]={'L',char('0'+lna_/10),char('0'+lna_%10),0};
    char v[4]={'V',char('0'+vga_/10),char('0'+vga_%10),0};
    lna_button_.set_text(l);vga_button_.set_text(v);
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
        choose_field(target);
    };
    show_owned(nav_,view);
}
void NativeProfile::choose_field(uint8_t target){
    if(target&&!loaded_)return;
    entry_target_=target;cursor_=entry_field().size();entry_char_=0;entry_refresh();
}
void NativeProfile::fields_refresh(){
    LocalButton* const fields[]={&profile_field_,&channel_field_,&start_field_,&stop_field_};
    const std::string* const values[]={&profile_name_,&channel_name_,&start_,&stop_};
    for(unsigned i=0;i<4;++i){
        std::string display{};
        const auto& s=*values[i];
        for(size_t j=0;j<=s.size();++j){
            if(i==entry_target_&&j==cursor_)display.push_back('|');
            if(j<s.size())display.push_back(s[j]);
        }
        fields[i]->set_text(display);
    }
}
void NativeProfile::entry_refresh(){
    field_button_.set_text(entry_target_==0?"FIELD: PROFILE":entry_target_==1?"FIELD: CHANNEL":entry_target_==2?"FIELD: START":"FIELD: STOP");
    const char ch=char((entry_target_>=2?'0':' ')+entry_char_);
    std::string label="ADD ";
    if(ch==' ')label+="SPACE";else label+=ch;
    char_add_.set_text(label);fields_refresh();
}
void NativeProfile::entry_rotate(int32_t delta){
    const int32_t count=entry_target_>=2?10:95;
    entry_char_=uint8_t((int32_t(entry_char_)+delta%count+count)%count);
    entry_refresh();
}
void NativeProfile::entry_add(){
    if(!editor_.draft()||(!loaded_&&entry_target_))return;
    auto& field=entry_field();
    const size_t limit=entry_target_>=2?19:31;
    const char ch=char((entry_target_>=2?'0':' ')+entry_char_);
    if(!neptun_indicator::draft_input::insert(field,cursor_,limit,ch)){status("Field full");return;}
    fields_refresh();
}
void NativeProfile::entry_delete(){
    if(!editor_.draft()||(!loaded_&&entry_target_))return;
    if(neptun_indicator::draft_input::erase(entry_field(),cursor_))fields_refresh();
}
void NativeProfile::dispatch(LocalButton& b){
    if(b.id==7){choose_field(loaded_?uint8_t((entry_target_+1)%4):0);return;}
    if(b.id==8){entry_rotate(-1);return;}
    if(b.id==9){entry_rotate(1);return;}
    if(b.id==10){entry_delete();return;}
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
        pe::Entry item=default_entry();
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
        mode_button_.set_text(mode_==pe::c::Mode::Manual?"MANUAL":mode_==pe::c::Mode::Auto?"AUTO":"GUARD");
    }else if(b.id==3){enabled_=!enabled_;enable_.set_text(enabled_?"ON":"OFF");}
    else if(b.id==4){sound_=!sound_;sound_button_.set_text(sound_?"SND":"MUT");}
}
}
