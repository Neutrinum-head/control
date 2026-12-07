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
           const rd::Stats* diag,const int16_t* band,const cal::Noise* noise,bool rf)
      :nav_(nav),editor_(editor),active_(active),actions_(actions),index_(index),page_index_(rf?0:6),diag_(diag),band_(band),noise_(noise){
        if(!editor_.draft()->count)page_index_=6;
        set_style(&normal_);
        header_.as_label();header_.set_parent_rect({4,4,232,16});add_child(&header_);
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
    Style normal_{font::fixed_5x8,Color::black(),Color::white()};
    Style value_style_{font::fixed_5x8,Color::black(),Color::cyan()};
    LocalButton header_,labels_[6],values_[6],prev_,next_,page_,apply_,cancel_;
    void bind(LocalButton& b,Rect r,int16_t id,bool value){
        b.set_parent_rect(r);b.id=id;b.set_style(value?&value_style_:&normal_);
        b.bind_action(this,select,value?rotate:nullptr);add_child(&b);
    }
    static void select(void* p,LocalButton& b){static_cast<ConfigMenu*>(p)->action(b.id,1);}
    static void rotate(void* p,LocalButton& b,int32_t delta){auto& self=*static_cast<ConfigMenu*>(p);if(self.page_index_<6||(self.page_index_==6&&b.id>=4))self.action(b.id,delta);}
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
        if(field==2)range.start=hz;else range.stop=hz;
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
        if(!ok)input_error_=true;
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
        case 0:labels_[i].set_text("PROFILE NAME");b.set_text(editor_.draft()->name.text());return;
        case 1:labels_[i].set_text("CHANNEL NAME");if(has)b.set_text(item().name.text());break;
        case 2:labels_[i].set_text("START (Hz)");if(has)b.set_text(pe::format_hz(item().settings.range.start).data);break;
        case 3:labels_[i].set_text("STOP (Hz)");if(has)b.set_text(pe::format_hz(item().settings.range.stop).data);break;
        case 4:labels_[i].set_text("MODE");if(has){const auto mode=item().settings.mode;b.set_text(mode==pe::c::Mode::Manual?"MANUAL":mode==pe::c::Mode::Auto?"AUTO":"GUARD");}break;
        case 5:labels_[i].set_text("CHANNEL");if(has)b.set_text(item().enabled?"ON":"OFF");break;
        }
        if(!has)b.set_text("---");
    }
    __attribute__((noipa,optimize("no-jump-tables","no-tree-switch-conversion")))
    void manage_row(unsigned i){
        auto& b=values_[i];b.set_focusable(i==0||(has_channel()&&i<5));
        switch(i){
        case 0:labels_[i].set_text("ADD CHANNEL");b.set_text("ADD");break;
        case 1:labels_[i].set_text("REMOVE CHANNEL");b.set_text("REMOVE");break;
        case 2:labels_[i].set_text("ALL CHANNELS");b.set_text("DEFAULT ALL");break;
        case 3:labels_[i].set_text("EXACT START Hz");b.set_text("EDIT");break;
        case 4:labels_[i].set_text("EXACT STOP Hz");b.set_text("EDIT");break;
        default:labels_[i].set_text("SOUND");b.set_text("SCALE PAGE");break;
        }
    }
    void refresh(){
        const auto* draft=editor_.draft();if(!draft)return;
        if(index_>=draft->count)index_=0;
        header_.set_text(input_error_?std::string_view("INVALID INPUT"):draft->count?item().name.text():draft->name.text());
        input_error_=false;
        page_.set_text(page_index_==0?"RF >":page_index_==1?"DSP >":page_index_==2?"SCALE >":page_index_==3?"LAST DIAG >":page_index_==4?"TIMING >":page_index_==5?"CAL >":page_index_==6?"CHANNEL >":"PROFILE >");
        for(unsigned i=0;i<6;++i){
            if(page_index_==6)identity_row(i);
            else if(page_index_==7)manage_row(i);
            else {const unsigned n=6*page_index_+i;labels_[i].set_text(label(n));if(has_channel())show_value(n,values_[i]);else{values_[i].set_text("---");values_[i].set_focusable(false);}}
        }
    }
    static __attribute__((noipa)) void initial_range(pe::Entry& e,int64_t start,int64_t stop){
        e.settings.range.start=start;e.settings.range.stop=stop;
    }
    void add_channel(){
        const auto* draft=editor_.draft();uint64_t id=1;
        for(size_t i=0;i<draft->count;++i)if(draft->entries[i].settings.id>=id){
            if(draft->entries[i].settings.id==UINT64_MAX){header_.set_text("ID EXHAUSTED");return;}
            id=draft->entries[i].settings.id+1;
        }
        pe::Entry e{};e.name.assign("LAB");e.settings.profile_generation=draft->generation;
        e.settings.id=id;e.settings.max_age_us=1000000;initial_range(e,99900000,100100000);
        if(editor_.append(e)!=pe::Result::Ok){header_.set_text("CANNOT ADD");return;}
        index_=draft->count-1;page_index_=6;refresh();
    }
    void profile_action(unsigned id,int delta){
        if(page_index_==7){
            if(id==0){add_channel();return;}
            if(!has_channel())return;
            if(id==1){
                if(calibrated_){header_.set_text("APPLY CAL FIRST");return;}
                if(editor_.remove(index_)!=pe::Result::Ok){header_.set_text("CANNOT REMOVE");return;}
                if(index_>=editor_.draft()->count&&index_)--index_;
            }else if(id==2){if(editor_.defaults()!=pe::Result::Ok)return;calibrated_=0;}
            else if(id==3||id==4){prompt(id-1,true);return;}
            else return;
        }else{
            if(id==0){prompt(0);return;}
            if(!has_channel())return;
            if(id<4){prompt(id);return;}
            if(id==4)item().settings.mode=static_cast<pe::c::Mode>(wrap(int(item().settings.mode),delta,3));
            else if(id==5)item().enabled=!item().enabled;
        }
        refresh();
    }
    __attribute__((noipa,optimize("no-jump-tables","no-tree-switch-conversion")))
    void action(int id,int delta){
        finish_input();
        const auto* draft=editor_.draft();if(!draft)return;
        if(id==10){editor_.cancel();if(actions_.finished)actions_.finished(actions_.context,false);return;}
        if(id==9){
            if(!actions_.stopped||!actions_.stopped(actions_.context)){header_.set_text("STOP REQUIRED");return;}
            for(size_t j=0;j<draft->count;++j)if((calibrated_&(1u<<j))&&!same_measurement(j)){header_.set_text("CAL RF CHANGED");return;}
            if(editor_.commit(active_,true)!=pe::Result::Ok){header_.set_text("INVALID SETTINGS");return;}
            if(actions_.finished)actions_.finished(actions_.context,true);
            return;
        }
        if(id==6||id==7){if(draft->count)index_=(index_+draft->count+(id==6?draft->count-1:1))%draft->count;refresh();return;}
        if(id==8){page_index_=(page_index_+1)%8;refresh();return;}
        if(id<0||id>=6)return;
        if(page_index_>=6){profile_action(unsigned(id),delta);return;}
        if(!has_channel())return;
        auto& e=item();auto& s=e.settings;
        const unsigned n=6*page_index_+id;
        if(n>=12&&n<=15){
            auto& scale=n<14?s.avg_scale:s.act_scale;
            const double lo=scale.low,hi=cal::high(scale);
            if(n&1)cal::bounds(scale,lo,bounded(int(std::round(hi)),delta,-119,3));
            else cal::bounds(scale,bounded(int(std::round(lo)),delta,-120,2),hi);
            refresh();return;
        }
        if(n==16){s.tone_scale.squelch=5*bounded(int(s.tone_scale.squelch/5),delta,-24,0);refresh();return;}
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
        refresh();
    }
};
}
