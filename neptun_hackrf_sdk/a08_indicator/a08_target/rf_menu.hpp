// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// One reusable native menu, editing only the existing stopped-profile draft.
// Raw diagnostics show the last completed block, never a live value after STOP.
namespace ui::external_app::neptun_indicator {
namespace bp=neptun_indicator::band_plan;
namespace rd=neptun_indicator::rf_diag;
class RfMenu final:public LocalRoot {
public:
    RfMenu(pe::Editor& editor,pe::Profile& active,ProfileActions actions,size_t index,
           const rd::Stats* diag,const int16_t* band)
      :editor_(editor),active_(active),actions_(actions),index_(index),diag_(diag),band_(band){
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
    std::string title() const override {return "NEPTUN RF / DSP";}
    void focus() override {cancel_.focus();}
private:
    pe::Editor& editor_;pe::Profile& active_;ProfileActions actions_;
    size_t index_{};unsigned page_index_{};
    const rd::Stats* diag_;const int16_t* band_;
    Style normal_{font::fixed_5x8,Color::black(),Color::white()};
    Style value_style_{font::fixed_5x8,Color::black(),Color::cyan()};
    LocalButton header_,labels_[6],values_[6],prev_,next_,page_,apply_,cancel_;
    void bind(LocalButton& b,Rect r,int16_t id,bool value){
        b.set_parent_rect(r);b.id=id;b.set_style(value?&value_style_:&normal_);
        b.bind_action(this,select,value?rotate:nullptr);add_child(&b);
    }
    static void select(void* p,LocalButton& b){static_cast<RfMenu*>(p)->action(b.id,1);}
    static void rotate(void* p,LocalButton& b,int32_t delta){static_cast<RfMenu*>(p)->action(b.id,delta);}
    static int wrap(int v,int delta,int count){return (v+delta%count+count)%count;}
    static int bounded(int v,int delta,int lo,int hi){
        if(delta>hi-lo)delta=hi-lo;if(delta<lo-hi)delta=lo-hi;
        const int n=v+delta;return n<lo?lo:n>hi?hi:n;
    }
    static void number(LocalButton& b,uint32_t n){b.set_text(pe::format_hz(n).data);}
    static void decimal(LocalButton& b,int16_t x){
        char s[8];neptun_indicator::local_format::decimal(x,s);b.set_text(s);
    }
    pe::Entry& item(){return editor_.draft()->entries[index_];}
    static __attribute__((noipa,optimize("no-jump-tables","no-tree-switch-conversion"))) const char* label(unsigned n){
        switch(n){
        case 0:return "LNA (dB)";case 1:return "VGA (dB)";case 2:return "RF AMP";
        case 3:return "RATE (MS/s)";case 4:return "APP DC OFFSET";case 5:return "SETTLE (ms)";
        case 6:return "CAPTURE SAMPLES";case 7:return "DSP FILTER";case 8:return "RF FILTER";
        case 9:return "FPGA DECIM*";case 10:return "AVERAGE BLOCKS";case 11:return "BAND FIT";
        case 12:return "AVG LOW (dB)";case 13:return "AVG dB/LED";case 14:return "ACT LOW (dB)";
        case 15:return "ACT dB/LED";case 16:return "TONE SQUELCH";case 17:return "SOUND";
        case 18:return "MEAN I (ADC)";case 19:return "MEAN Q (ADC)";case 20:return "RMS IQ (ADC)";
        case 21:return "PEAK IQ (ADC)";case 22:return "RAILS / 2048";case 23:return "BAND (dBFS)";
        case 24:return "LAST RATE Hz";case 25:return "CAPTURE (ms)";case 26:return "DSP (ms)";
        case 27:return "ADC SAMPLES";case 28:return "BLOCK SNAPSHOT";default:return "LPF POLICY";
        }
    }
    __attribute__((noipa,optimize("no-jump-tables","no-tree-switch-conversion")))
    void show_value(unsigned n,LocalButton& b){
        auto& e=item();auto& s=e.settings;const auto& d=diag_[index_];
        const bool edit=n<=5||n==10||(n>=12&&n<=17);
        b.set_focusable(edit);
        if(n>=18&&!rd::valid(d)){b.set_text("---");return;}
        switch(n){
        case 0:number(b,e.lna);break;case 1:number(b,e.vga);break;
        case 2:b.set_text(e.amp?"ON":"OFF");break;
        case 3:number(b,bp::sample_rate(e.rf)/1000000);break;
        case 4:b.set_text(e.rf.dc==0?"AUTO":e.rf.dc==1?"OFF":"OFFSET");break;
        case 5:number(b,e.settle_ms);break;
        case 6:b.set_text("2048");break;case 7:b.set_text("IIR LP4");break;
        case 8:b.set_text("AUTO SDK");break;case 9:number(b,2u<<e.rf.rate);break;
        case 10:number(b,bp::blocks(e.rf));break;
        case 11:b.set_text(bp::supported(s.range.stop-s.range.start,e.rf)?"OK":"CHANGE RATE/DC");break;
        case 12:decimal(b,int16_t(s.avg_scale.low*10));break;
        case 13:decimal(b,int16_t(s.avg_scale.step*10));break;
        case 14:decimal(b,int16_t(s.act_scale.low*10));break;
        case 15:decimal(b,int16_t(s.act_scale.step*10));break;
        case 16:decimal(b,int16_t(s.tone_scale.squelch*10));break;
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
    void refresh(){
        const auto* draft=editor_.draft();
        if(!draft||!draft->count)return;
        if(index_>=draft->count)index_=0;
        header_.set_text(item().name.text());
        page_.set_text(page_index_==0?"RF >":page_index_==1?"DSP >":page_index_==2?"SCALE >":page_index_==3?"LAST DIAG >":"TIMING >");
        for(unsigned i=0;i<6;++i){const unsigned n=6*page_index_+i;labels_[i].set_text(label(n));show_value(n,values_[i]);}
    }
    __attribute__((noipa,optimize("no-jump-tables","no-tree-switch-conversion")))
    void action(int id,int delta){
        const auto* draft=editor_.draft();if(!draft||!draft->count)return;
        if(id==10){editor_.cancel();actions_.finished(actions_.context,false);return;}
        if(id==9){
            if(actions_.stopped(actions_.context)&&editor_.commit(active_,true)==pe::Result::Ok)actions_.finished(actions_.context,true);
            else header_.set_text("INVALID SETTINGS");
            return;
        }
        if(id==6||id==7){index_=(index_+draft->count+(id==6?draft->count-1:1))%draft->count;refresh();return;}
        if(id==8){page_index_=(page_index_+1)%5;refresh();return;}
        auto& e=item();auto& s=e.settings;
        switch(6*page_index_+id){
        case 0:e.lna=uint8_t(8*wrap(e.lna/8,delta,6));break;
        case 1:e.vga=uint8_t(2*wrap(e.vga/2,delta,32));break;
        case 2:e.amp=!e.amp;break;
        case 3:e.rf.rate=uint8_t(wrap(e.rf.rate,delta,3));break;
        case 4:e.rf.dc=uint8_t(wrap(e.rf.dc,delta,3));break;
        case 5:e.settle_ms=uint16_t(5*bounded(e.settle_ms/5,delta,1,40));break;
        case 10:e.rf.average=uint8_t(wrap(e.rf.average,delta,4));break;
        case 12:s.avg_scale.low=5*bounded(int(s.avg_scale.low/5),delta,-24,0);break;
        case 13:s.avg_scale.step=0.5*wrap(int(s.avg_scale.step*2)-1,delta,4)+0.5;break;
        case 14:s.act_scale.low=5*bounded(int(s.act_scale.low/5),delta,-24,0);break;
        case 15:s.act_scale.step=0.5*wrap(int(s.act_scale.step*2)-1,delta,4)+0.5;break;
        case 16:s.tone_scale.squelch=5*bounded(int(s.tone_scale.squelch/5),delta,-24,0);break;
        case 17:s.audio=!s.audio;break;
        default:return;
        }
        refresh();
    }
};
}
