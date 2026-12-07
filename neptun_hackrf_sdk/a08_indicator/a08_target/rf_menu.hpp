// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "native_profile.hpp"
#include "ui_receiver.hpp"
#include "ui_textentry.hpp"
// One reusable native menu, editing only the existing stopped-profile draft.
// Raw diagnostics show the last completed block, never a live value after STOP.
namespace ui::external_app::neptun_indicator {
namespace bp=neptun_indicator::band_plan;
namespace rd=neptun_indicator::rf_diag;
namespace ns=neptun_indicator::native_storage;
struct ConfigActions {
    bool (*bank)(void*,int){};
    bool (*save)(void*,const ns::General&){};
    unsigned (*current)(void*){};
};
void show_owned(NavigationView&,View*);
// Explicit app-owned bytes, not a compiler-generated pointer table.
__attribute__((section(".rodata.ui.external_app.neptun_indicator.rf_labels"),used))
static const char rf_labels[]=
    "LNA (dB)\0"
    "VGA (dB)\0"
    "RF AMP\0"
    "RATE (MS/s)\0"
    "APP DC OFFSET\0"
    "SETTLE (ms)\0"
    "CAPTURE SAMPLES\0"
    "DSP FILTER\0"
    "RF FILTER\0"
    "FPGA DECIM*\0"
    "AVERAGE BLOCKS\0"
    "BAND FIT\0"
    "AVG LOW (dB)\0"
    "AVG HIGH (dB)\0"
    "ACT LOW (dB)\0"
    "ACT HIGH (dB)\0"
    "TONE SQUELCH\0"
    "SOUND\0"
    "MEAN I (ADC)\0"
    "MEAN Q (ADC)\0"
    "RMS IQ (ADC)\0"
    "PEAK IQ (ADC)\0"
    "RAILS / 2048\0"
    "BAND (dBFS)\0"
    "LAST RATE Hz\0"
    "CAPTURE (ms)\0"
    "DSP (ms)\0"
    "ADC SAMPLES\0"
    "BLOCK SNAPSHOT\0"
    "LPF POLICY\0"
    "AVG BASE (dB)\0"
    "ACT BASE (dB)\0"
    "VALID BLOCKS\0"
    "CAL ZERO CH\0"
    "CAL METHOD\0"
    "CAL MARGIN\0";
__attribute__((section(".rodata.ui.external_app.neptun_indicator.rf_label_offsets"),used))
static constexpr uint16_t rf_label_offsets[]={0,9,18,25,37,51,63,79,90,100,112,127,136,149,163,176,190,203,209,222,235,248,262,275,287,300,313,322,334,349,360,374,388,401,413,424};
class ConfigMenu final:public LocalRoot {
public:
    ConfigMenu(NavigationView& nav,pe::Editor& editor,pe::Profile& active,ProfileActions actions,size_t index,
           const rd::Stats* diag,const int16_t* band,const cal::Noise* noise,bool settings,bool overview,
           const ns::General& general,ConfigActions config)
      :nav_(nav),editor_(editor),active_(active),actions_(actions),index_(index),page_index_(settings?0:overview?7:6),diag_(diag),band_(band),noise_(noise),
       settings_(settings),general_(general),config_(config){
        if(!editor_.draft()->count&&!settings_)page_index_=7;
        set_style(&normal_);
        bind(header_,{4,4,232,16},11,true);header_.set_focusable(!settings_);
        for(unsigned i=0;i<6;++i){
            auto& l=labels_[i];l.as_label();l.set_parent_rect({4,Coord(26+34*i),116,30});l.set_style(&normal_);add_child(&l);
            bind(values_[i],{122,Coord(26+34*i),114,30},int16_t(i),true);
        }
        bind(prev_,{4,234,48,24},6,false);prev_.set_text("CH-");
        bind(next_,{56,234,48,24},7,false);next_.set_text("CH+");
        bind(page_,{108,234,128,24},8,false);
        bind(apply_,{4,270,112,28},9,false);apply_.set_text("APPLY");
        bind(cancel_,{124,270,112,28},10,false);cancel_.set_text("CANCEL");
        refresh();
    }
    std::string title() const override {
        std::string value;
        assign_text(value, "n-INDICATOR");
        return value;
    }
    void focus() override {finish_input();refresh();cancel_.focus();}
private:
    NavigationView& nav_;pe::Editor& editor_;pe::Profile& active_;ProfileActions actions_;
    size_t index_{};unsigned page_index_{};uint32_t calibrated_{};
    std::string input_;uint8_t pending_{255};bool input_error_{};
    const rd::Stats* diag_;const int16_t* band_;const cal::Noise* noise_;
    bool settings_{},changed_{},general_changed_{};ns::General general_{};ConfigActions config_{};
    Style normal_{font::fixed_5x8,Color::black(),Color::white()};
    Style value_style_{font::fixed_5x8,Color::black(),Color::cyan()};
    LocalButton header_,labels_[6],values_[6],prev_,next_,page_,apply_,cancel_;
    void bind(LocalButton& b,Rect r,int16_t id,bool value){
        b.set_parent_rect(r);b.id=id;b.set_style(value?&value_style_:&normal_);
        b.bind_action(this,select,value?rotate:nullptr);add_child(&b);
    }
    static void select(void* p,LocalButton& b){static_cast<ConfigMenu*>(p)->action(b.id,1);}
    static void rotate(void* p,LocalButton& b,int32_t delta){
        auto& self=*static_cast<ConfigMenu*>(p);if(!delta)return;
        if(b.id==11&&!self.settings_){self.change_profile(delta);return;}
        if(self.settings_||self.page_index_==0||self.page_index_==2||(self.page_index_==6&&b.id>=4))self.action(b.id,delta);
    }
    static int wrap(int v,int delta,int count){return (v+delta%count+count)%count;}
    static int bounded(int v,int delta,int lo,int hi){
        if(delta>hi-lo)delta=hi-lo;if(delta<lo-hi)delta=lo-hi;
        const int n=v+delta;return n<lo?lo:n>hi?hi:n;
    }
    static __attribute__((noipa)) void number(LocalButton& b,uint32_t n){b.set_text(pe::format_hz(n).data);}
    static __attribute__((noipa)) void decimal(LocalButton& b,int16_t x){
        char s[8];neptun_indicator::local_format::decimal(x,s);b.set_text(s);
    }
    pe::Entry& item(){return editor_.draft()->entries[index_];}
    bool same_measurement(size_t j)const{
        if(j>=active_.count||j>=editor_.draft()->count)return false;
        const auto& a=active_.entries[j];const auto& b=editor_.draft()->entries[j];
        return a.settings.id==b.settings.id&&a.settings.mode==b.settings.mode&&
            a.settings.range.start==b.settings.range.start&&a.settings.range.stop==b.settings.range.stop&&
            a.lna==b.lna&&a.vga==b.vga&&a.amp==b.amp&&a.settle_ms==b.settle_ms&&
            a.rf.rate==b.rf.rate&&a.rf.dc==b.rf.dc&&a.rf.average==b.rf.average;
    }
    static const char* label(unsigned n){return rf_labels+rf_label_offsets[n<36?n:35];}
    __attribute__((noipa,optimize("no-jump-tables","no-tree-switch-conversion")))
    void show_value(unsigned n,LocalButton& b){
        auto& e=item();auto& s=e.settings;const auto& d=diag_[index_];
        const bool edit=n<=5||n==10||(n>=12&&n<=17)||n==33;
        b.set_focusable(edit);
        if(n>=18&&!same_measurement(index_)){b.set_text(n==33?"RF CHANGED":"---");return;}
        if(n>=30){const auto& z=noise_[index_];
            if(n==30||n==31){decimal(b,z.count?(n==30?z.avg:z.act):neptun_indicator::presentation::unavailable);}
            else if(n==32)number(b,z.count);
            else if(n==33)b.set_text(!same_measurement(index_)?"RF CHANGED":z.ready()?"APPLY ZERO":"NEED 32 BLOCKS");
            else if(n==34)b.set_text("50 OHM / STOP");else b.set_text("+1.0 dB");return;
        }
        if(n>=18&&!rd::valid(d)){b.set_text("---");return;}
        if(n>=12&&n<=15){const auto& scale=n<14?s.avg_scale:s.act_scale;decimal(b,int16_t(std::round(10*((n&1)?cal::high(scale):scale.low))));return;}
        if(n==16){decimal(b,int16_t(s.tone_scale.squelch*10));return;}
        switch(n){
        case 0:number(b,e.lna);break;case 1:number(b,e.vga);break;
        case 2:b.set_text(e.amp?"ON":"OFF");break;
        case 3:number(b,bp::sample_rate(e.rf)/1000000);break;
        case 4:b.set_text(e.rf.dc==0?"AUTO":e.rf.dc==1?"OFF":"OFFSET");break;
        case 5:number(b,e.settle_ms);break;
        case 6:b.set_text("2048");break;case 7:b.set_text("IIR LP4");break;
        case 8:b.set_text("AUTO SDK");break;case 9:number(b,2u<<e.rf.rate);break;
        case 10:number(b,bp::blocks(e.rf));break;
        case 11:{
            const uint64_t width=s.range.stop-s.range.start;
            const auto rf=bp::effective(width,e.rf);
            b.set_text(width>bp::max_width(e.rf)?"SCAN / LAST TILE":width<bp::min_width(rf)?"MIN BW":rf.rate!=e.rf.rate?"AUTO RATE":"OK");break;
        }
        case 17:b.set_text(s.audio?"ON":"OFF");break;
        case 18:decimal(b,int16_t(d.sum_i*10/2048));break;
        case 19:decimal(b,int16_t(d.sum_q*10/2048));break;
        case 20:decimal(b,int16_t(std::sqrt(float(d.sum_power)/2048.0f)*10.0f+0.5f));break;
        case 21:decimal(b,int16_t(std::sqrt(float(d.peak_power))*10.0f+0.5f));break;
        case 22:number(b,d.rails);break;case 23:decimal(b,band_[index_]);break;
        case 24:number(b,d.rate);break;case 25:number(b,d.capture_ms);break;
        case 26:number(b,d.dsp_ms);break;case 27:b.set_text("2048");break;
        case 28:b.set_text("LAST / NOT LIVE");break;default:b.set_text("SDK AUTO");break;
        }
    }
    bool has_channel()const{return index_<editor_.draft()->count;}
    void set_frequency(unsigned field,int64_t hz){
        if(!has_channel()||hz<0||hz>7000000000LL)return;
        auto& range=item().settings.range;
        if(field==2)range.start=hz;else range.stop=hz;changed_=true;
    }
    void finish_input(){
        if(pending_==255)return;
        const unsigned field=pending_;pending_=255;
        bool ok=false;
        if(field==0)ok=editor_.rename(input_)==pe::Result::Ok;
        else if(has_channel()){
            if(field==1)ok=item().name.assign(input_);
            else {int64_t hz=0;ok=pe::parse_hz(input_,hz)&&hz>=0&&hz<=7000000000LL;if(ok)set_frequency(field,hz);}
        }
        input_.clear();
        if(!ok)input_error_=true;else changed_=true;
    }
    static __attribute__((noipa)) void assign_text(std::string& target, std::string_view text) {
        target.assign(text.data(), text.size());
    }
    void prompt(unsigned field,bool exact=false){
        if(field&&!has_channel())return;
        if(field>=2&&!exact){
            auto* v=new FrequencyKeypadView(nav_,field==2?item().settings.range.start:item().settings.range.stop);
            v->on_changed=[this,field](rf::Frequency hz){set_frequency(field,hz);refresh();};
            show_owned(nav_,v);return;
        }
        if (field == 0) {
            assign_text(input_, editor_.draft()->name.text());
        } else if (field == 1) {
            assign_text(input_, item().name.text());
        } else {
            const auto hz = pe::format_hz(field == 2 ? item().settings.range.start
                                                     : item().settings.range.stop);
            assign_text(input_, hz.data);
        }
        pending_=uint8_t(field);
        text_prompt(nav_,input_,field<2?31u:19u,field<2?ENTER_KEYBOARD_MODE_ALPHA:ENTER_KEYBOARD_MODE_DIGITS);
    }
    __attribute__((noipa,optimize("no-jump-tables","no-tree-switch-conversion")))
    void identity_row(unsigned i){
        auto& b=values_[i];const bool has=has_channel();
        b.set_focusable(i==0||has);
        switch(i){
        case 0:labels_[i].set_text("CHANNEL NO");number(b,unsigned(index_+1));b.set_focusable(false);return;
        case 1:labels_[i].set_text("CHANNEL NAME");if(has)b.set_text(item().name.text());break;
        case 2:labels_[i].set_text("START (Hz)");if(has)b.set_text(pe::format_hz(item().settings.range.start).data);break;
        case 3:labels_[i].set_text("STOP (Hz)");if(has)b.set_text(pe::format_hz(item().settings.range.stop).data);break;
        case 4:labels_[i].set_text("MODE");if(has){const auto mode=item().settings.mode;b.set_text(mode==pe::c::Mode::Manual?"MANUAL":mode==pe::c::Mode::Auto?"AUTO":"GUARD");}break;
        case 5:labels_[i].set_text("CHANNEL");if(has)b.set_text(item().enabled?"ON":"OFF");break;
        }
        if(!has)b.set_text("---");
    }
    void manage_row(unsigned i){
        auto& b=values_[i];char name[]="CH 1";name[3]=char('1'+i);labels_[i].set_text(name);
        const auto* d=editor_.draft();b.set_focusable(i<d->count);
        b.set_text(i<d->count?d->entries[i].name.text():std::string_view("---"));
    }
    void general_row(unsigned i){
        auto& b=values_[i];b.set_focusable(true);
        if(page_index_==0){
            labels_[i].set_text(label(i));
            if(i==0)number(b,general_.lna);else if(i==1)number(b,general_.vga);
            else if(i==2)b.set_text(general_.amp?"ON":"OFF");
            else if(i==3)number(b,20u>>general_.rate);
            else if(i==4)b.set_text(general_.dc==0?"AUTO":general_.dc==1?"OFF":"OFFSET");
            else number(b,general_.settle_ms);
        }else{
            if(i==0){labels_[i].set_text("AVERAGE BLOCKS");number(b,1u<<general_.average);}
            else if(i==1){labels_[i].set_text("EXTERNAL ATT dB");decimal(b,int16_t(general_.external_att_tenths));}
            else if(i==2){labels_[i].set_text("CAL REFERENCE");b.set_text(general_.reference?"ATT INPUT":"RX INPUT");}
            else if(i==3){labels_[i].set_text("VOLUME");number(b,general_.volume);}
            else if(i==4){labels_[i].set_text("LEVEL UNITS");b.set_text("dBFS / RAW");b.set_focusable(false);}
            else {labels_[i].set_text("VERSION");b.set_text("F17 CANDIDATE");b.set_focusable(false);}
        }
    }
    void general_action(unsigned i,int delta){
        if(page_index_==0){
            if(i==0)general_.lna=uint8_t(8*wrap(general_.lna/8,delta,6));
            else if(i==1)general_.vga=uint8_t(2*wrap(general_.vga/2,delta,32));
            else if(i==2)general_.amp^=1;
            else if(i==3)general_.rate=uint8_t(wrap(general_.rate,delta,3));
            else if(i==4)general_.dc=uint8_t(wrap(general_.dc,delta,3));
            else if(i==5)general_.settle_ms=uint16_t(5*bounded(general_.settle_ms/5,delta,1,40));
            else return;
        }else{
            if(i==0)general_.average=uint8_t(wrap(general_.average,delta,4));
            else if(i==1)general_.external_att_tenths=uint16_t(bounded(general_.external_att_tenths,delta,0,1000));
            else if(i==2)general_.reference^=1;
            else if(i==3)general_.volume=uint8_t(bounded(general_.volume,delta,0,99));
            else return;
        }
        general_changed_=true;refresh();
    }
    void change_profile(int delta){
        finish_input();
        if(changed_){header_.set_text("APPLY / CANCEL FIRST");return;}
        if(!config_.bank||!config_.bank(actions_.context,delta)){header_.set_text("PROFILE READ FAILED");return;}
        index_=0;page_index_=7;refresh();
    }
    void refresh(){
        const auto* draft=editor_.draft();if(!draft)return;
        if(index_>=draft->count)index_=0;
        if(input_error_)header_.set_text("INVALID INPUT");
        else if(settings_)header_.set_text("SET / DEFAULTS & DIAG");
        else if(draft->count!=ns::channel_slots)header_.set_text("LEGACY >6 / F16");
        else {
            const auto name=draft->name.text();const unsigned bank=config_.current?config_.current(actions_.context)+1:1;
            char line[40];line[0]='P';line[1]=char('0'+bank/10);line[2]=char('0'+bank%10);line[3]=' ';
            size_t n=4;for(char c:name)if(n<sizeof line-1)line[n++]=c;line[n]=0;header_.set_text(line);
        }
        input_error_=false;
        page_.set_text(page_index_==0?(settings_?"RF DEFAULTS >":"RF / DSP >"):page_index_==1?"GENERAL >":page_index_==2?"SCALE >":page_index_==3?"LAST DIAG >":page_index_==4?"TIMING >":page_index_==5?"CAL >":page_index_==6?"CHANNEL >":"PROFILE >");
        prev_.set_focusable((settings_&&page_index_>=3)||(!settings_&&page_index_!=7));
        next_.set_focusable((settings_&&page_index_>=3)||(!settings_&&page_index_!=7));
        for(unsigned i=0;i<6;++i){
            if(settings_&&page_index_<2){general_row(i);continue;}
            if(page_index_==6)identity_row(i);
            else if(page_index_==7)manage_row(i);
            else {
                const unsigned n=!settings_&&page_index_==0&&i==4?10:6*page_index_+i;
                if(!settings_&&page_index_==0&&i==5){labels_[i].set_text("");values_[i].set_text("");values_[i].set_focusable(false);continue;}
                labels_[i].set_text(label(n));if(has_channel())show_value(n,values_[i]);else{values_[i].set_text("---");values_[i].set_focusable(false);}
            }
        }
    }
    void profile_action(unsigned id,int delta){
        if(editor_.draft()->count!=ns::channel_slots)return;
        if(page_index_==7){if(id<editor_.draft()->count){index_=id;page_index_=6;refresh();}return;}
        if(!has_channel()||id==0)return;
        if(id<4){prompt(id,id>=2);return;}
        if(id==4)item().settings.mode=static_cast<pe::c::Mode>(wrap(int(item().settings.mode),delta,3));
        else if(id==5)item().enabled=!item().enabled;
        changed_=true;refresh();
    }
    __attribute__((noipa,optimize("no-jump-tables","no-tree-switch-conversion")))
    void action(int id,int delta){
        finish_input();
        const auto* draft=editor_.draft();if(!draft)return;
        if(id==10){editor_.cancel();if(actions_.finished)actions_.finished(actions_.context,false);return;}
        if(id==11){if(!settings_)prompt(0);return;}
        if(id==9){
            if(!actions_.stopped||!actions_.stopped(actions_.context)){header_.set_text("STOP REQUIRED");return;}
            for(size_t j=0;j<draft->count;++j)if((calibrated_&(1u<<j))&&!same_measurement(j)){header_.set_text("CAL RF CHANGED");return;}
            if(draft->count!=ns::channel_slots){header_.set_text("LEGACY >6 / F16");return;}
            if(settings_&&general_changed_&&(!config_.save||!config_.save(actions_.context,general_))){header_.set_text("SET SAVE FAILED");return;}
            const bool applied=settings_?calibrated_!=0:changed_;
            if(applied){
                if(editor_.commit(active_,true)!=pe::Result::Ok){header_.set_text("INVALID SETTINGS");return;}
            }else editor_.cancel();
            if(actions_.finished)actions_.finished(actions_.context,applied);
            return;
        }
        if(id==6||id==7){if(draft->count)index_=(index_+draft->count+(id==6?draft->count-1:1))%draft->count;refresh();return;}
        if(id==8){
            if(settings_)page_index_=page_index_==0?1:page_index_==1?3:page_index_==3?4:page_index_==4?5:0;
            else page_index_=page_index_==7?6:page_index_==6?0:page_index_==0?2:7;
            refresh();return;
        }
        if(id<0||id>=6)return;
        if(settings_&&page_index_<2){general_action(unsigned(id),delta);return;}
        if(page_index_>=6){profile_action(unsigned(id),delta);return;}
        if(!settings_&&page_index_==0&&id==5)return;
        if(settings_&&page_index_>=3&&page_index_!=5)return;
        if(!has_channel())return;
        auto& e=item();auto& s=e.settings;
        const unsigned n=!settings_&&page_index_==0&&id==4?10:6*page_index_+id;
        if(n>=12&&n<=15){
            auto& scale=n<14?s.avg_scale:s.act_scale;
            const double lo=scale.low,hi=cal::high(scale);
            if(n&1)cal::bounds(scale,lo,bounded(int(std::round(hi)),delta,-119,3));
            else cal::bounds(scale,bounded(int(std::round(lo)),delta,-120,2),hi);
            changed_=true;refresh();return;
        }
        if(n==16){s.tone_scale.squelch=5*bounded(int(s.tone_scale.squelch/5),delta,-24,0);changed_=true;refresh();return;}
        if(n==33){if(index_>=32||!same_measurement(index_)||!noise_[index_].apply(s))header_.set_text("CAL NOT READY");else{calibrated_|=1u<<index_;refresh();}return;}
        switch(n){
        case 0:e.lna=uint8_t(8*wrap(e.lna/8,delta,6));break;
        case 1:e.vga=uint8_t(2*wrap(e.vga/2,delta,32));break;
        case 2:e.amp=!e.amp;break;
        case 3:e.rf.rate=uint8_t(wrap(e.rf.rate,delta,3));break;
        case 4:e.rf.dc=uint8_t(wrap(e.rf.dc,delta,3));break;
        case 5:e.settle_ms=uint16_t(5*bounded(e.settle_ms/5,delta,1,40));break;
        case 10:e.rf.average=uint8_t(wrap(e.rf.average,delta,4));break;
        case 17:s.audio=!s.audio;break;
        default:return;
        }
        changed_=true;refresh();
    }
};
}
