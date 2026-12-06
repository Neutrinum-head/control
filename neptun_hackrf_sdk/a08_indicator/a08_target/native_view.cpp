// SPDX-License-Identifier: GPL-2.0-or-later
#include "native_view.hpp"
#include "portapack.hpp"
#include "audio.hpp"
#include <cstring>
namespace ui::external_app::neptun_indicator {
namespace pv=neptun_indicator::presentation;
namespace nu=neptun_indicator::numeric;
// Named immutable app-owned constant; no aggregate temporary outside PPMA.
__attribute__((section(".rodata.ui.external_app.neptun_indicator.empty_record"),used))
static const model::ViewRecord empty_record_value{};
static __attribute__((noipa)) const model::ViewRecord& empty_record(){return empty_record_value;}
static Rect rect(geom::Region r){return {Coord(r.x),Coord(r.y),Dim(r.w),Dim(r.h)};}
static void label(char* out,size_t cap,std::string_view s){
    if(!cap)return;
    std::memset(out,0,cap);
    const size_t n=s.size()<cap-1?s.size():cap-1;
    for(size_t i=0;i<n;++i){const unsigned c=static_cast<unsigned char>(s[i]);out[i]=c>=32&&c<=126?char(c):'?';}
    if(s.size()>n&&n>=3){out[n-3]='.';out[n-2]='.';out[n-1]='.';}
    out[n]=0;
}
void Meter::present(const model::ViewRecord& v,uint16_t rails,uint16_t peaks){
    // No default-initialized aggregate temporary: GCC9 emitted a 24-byte
    // anonymous zero template for Readout. Every scalar/byte is assigned.
    char primary[8],secondary[8];
    const auto& r=v.record.row;
    bool good=v.quality==model::c::Quality::Fresh&&(r.flags&pv::Fresh);
    uint32_t primary_count=good&&(r.flags&pv::PrimaryBar)?r.primary_count:0u;
    uint32_t secondary_count=good&&(r.flags&pv::SecondaryBar)?r.secondary_count:0u;
    if(primary_count>geom::segments||secondary_count>geom::segments){
        good=false;primary_count=secondary_count=0;
    }
    neptun_indicator::local_format::decimal(good?r.primary:pv::unavailable,primary);
    neptun_indicator::local_format::decimal(good?r.secondary:pv::unavailable,secondary);
    if(rails){
        std::memset(primary,0,sizeof primary);std::memset(secondary,0,sizeof secondary);
        std::memcpy(primary,"OVL",3);
        unsigned n=rails;for(int i=3;i>=0;--i){secondary[i]=char('0'+n%10);n/=10;}
        good=false;primary_count=secondary_count=0;
    }
    if(peaks_==peaks&&rails_==rails&&available_==good&&values_.primary_count==primary_count&&values_.secondary_count==secondary_count&&
       std::strcmp(values_.primary.data,primary)==0&&std::strcmp(values_.secondary.data,secondary)==0)return;
    std::memcpy(values_.primary.data,primary,sizeof primary);
    std::memcpy(values_.secondary.data,secondary,sizeof secondary);
    values_.primary_count=primary_count;values_.secondary_count=secondary_count;
    rails_=rails;peaks_=peaks;available_=good;set_dirty();
}
void Meter::paint(Painter& p){
    const auto r=screen_rect();
    if(r.width()!=240||r.height()!=30)return;
    p.fill_rectangle(r,Color::black());
    for(unsigned j=0;j<2;++j){
        const unsigned count=j?values_.secondary_count:values_.primary_count;
        const Color lit=j?Color::yellow():Color::green();
        const Color dim=available_?(j?Color::RGB(0x39331b):Color::RGB(0x193826)):Color::dark_grey();
        const unsigned peak=(peaks_>>(8*j))&255u;
        for(unsigned k=0;k<geom::segments;++k){
            const bool mark=k<peak&&peak-k<=2&&peak<=geom::segments;
            p.fill_rectangle(Rect{Coord(r.left()+4+3*k),Coord(r.top()+3+13*j),2,10},mark?Color::red():available_&&k<count?lit:dim);
        }
        const auto text=j?values_.secondary:values_.primary;
        const Style s{font::fixed_5x8,Color::black(),rails_?Color::red():available_?lit:Color::grey()};
        p.draw_string(Point{Coord(r.left()+186),Coord(r.top()+4+13*j)},s,std::string_view{text.data});
    }
}
NativeView::NativeView(Actions actions):actions_{actions}{
    set_style(&small_);
    bind(profile_,geom::profile,22);profile_.set_style(&heading_);profile_.bind_action(this,selected,bank_rotated);
    for(unsigned i=0;i<geom::visible_rows;++i){
        auto& row=rows_[i];
        bind(row.name,geom::name(i),int16_t(i*3));
        row.name.set_style(&heading_);
        row.frequency.as_label();row.frequency.set_parent_rect(rect(geom::frequency(i)));row.frequency.set_style(&heading_);add_child(&row.frequency);
        bind(row.audio,geom::audio(i),int16_t(i*3+1));
        bind(row.enable,geom::enable(i),int16_t(i*3+2));row.enable.bind_action(this,selected,bank_rotated);
        const auto area=geom::row(i);
        row.meter.set_parent_rect(Rect{0,Coord(area.y+14),240,30});add_child(&row.meter);
        clear(i);
    }
    bind(run_,geom::button(0),18);run_.set_text("START");
    bind(settings_,geom::button(1),19);settings_.set_text("SET");
    bind(profiles_,geom::button(2),20);profiles_.set_text("PROFILE");
    bind(volume_,geom::button(3),21);volume_.bind_action(this,selected,volume_rotated);volume_.set_text("VOL");
    profile_.set_text("NO PROFILE");
}
void NativeView::bind(LocalButton& button,geom::Region r,int16_t id){
    button.set_parent_rect(rect(r));button.set_style(&small_);button.id=id;
    button.bind_action(this,selected);
    add_child(&button);
}
void NativeView::selected(void* owner,LocalButton& b){static_cast<NativeView*>(owner)->dispatch(b);}
void NativeView::volume_rotated(void*,LocalButton& b,int32_t delta){
    auto& rx=portapack::receiver_model;
    if(delta){
        const int n=int(rx.normalized_headphone_volume())+std::clamp<int32_t>(delta,-99,99);
        rx.set_headphone_volume(volume_t::decibel(std::clamp(n,0,99)-99)+audio::headphone::volume_range().max);
    }
    const unsigned v=rx.normalized_headphone_volume();
    char label[7]={'V','O','L',' ',char('0'+v/10),char('0'+v%10),0};
    b.set_text(label);
}
void NativeView::bank_rotated(void* owner,LocalButton& b,int32_t delta){
    auto& self=*static_cast<NativeView*>(owner);
    if(!delta||!self.actions_.request)return;
    if(b.id==22)self.actions_.request(self.actions_.context,delta>0?Command::BankNext:Command::BankPrev,0);
    else if(b.id>=0&&b.id<18&&self.rows_[unsigned(b.id)/3].initialized)
        self.actions_.request(self.actions_.context,delta>0?Command::AttMore:Command::AttLess,unsigned(b.id)/3);
}
void NativeView::dispatch(LocalButton& b){
    if(!actions_.request||b.id<0||b.id>22)return;
    const unsigned id=unsigned(b.id);
    if(id<18){
        const unsigned slot=id/3;
        if(!rows_[slot].initialized)return;
        const unsigned key=id%3;
        actions_.request(actions_.context,key==0?Command::Select:key==1?Command::Audio:Command::Enable,slot);
        return;
    }
    if(id==21){volume_rotated(this,b,0);return;}
    const Command cmd=id==18?Command::Run:id==19?Command::Settings:id==20?Command::Profiles:id==21?Command::Volume:Command::Page;
    actions_.request(actions_.context,cmd,0);
}
std::string NativeView::title() const{return "n-INDICATOR";}
void NativeView::focus(){run_.focus();}
void NativeView::set_profile(std::string_view name,bool running,unsigned bank){
    if(bank<4)bank_=uint8_t(bank);
    char line[48];line[0]='P';line[1]=char('1'+bank_);line[2]=' ';
    label(line+3,sizeof line-3,name);profile_.set_text(line);
    if(running_!=running){running_=running;run_.set_text(running?"STOP":"START");}
}
void NativeView::present(unsigned slot,std::string_view name,std::string_view range,bool enabled,bool audio,const model::ViewRecord& record,uint16_t rails,uint16_t peaks,unsigned att){
    if(slot>=geom::visible_rows)return;
    auto& row=rows_[slot];char nm[16],fq[21];label(nm,sizeof nm,name);label(fq,sizeof fq,range);
    row.name.set_text(nm);row.frequency.set_text(fq);
    if(att){
        char a[5]={enabled?'A':'a',char('0'+att/100),char('0'+att/10%10),char('0'+att%10),0};
        if(att<100){a[1]=a[2];a[2]=a[3];a[3]=0;}
        row.enable.set_text(a);
    }else row.enable.set_text(enabled?"ON":"OFF");
    row.audio.set_text(audio?"SND":"MUT");
    if(!row.initialized){
        row.initialized=true;
        row.name.set_focusable(true);row.audio.set_focusable(true);row.enable.set_focusable(true);
    }
    row.meter.present(enabled?record:empty_record(),enabled?rails:0,enabled?peaks:0);
}
void NativeView::clear(unsigned slot){
    if(slot>=geom::visible_rows)return;
    auto& row=rows_[slot];row.initialized=false;
    row.name.set_text("---");row.frequency.set("");
    row.audio.set_text("---");row.enable.set_text("OFF");
    row.name.set_focusable(false);row.audio.set_focusable(false);row.enable.set_focusable(false);
    row.meter.present(empty_record());
}
}
