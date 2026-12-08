// SPDX-License-Identifier: GPL-2.0-or-later
#include "native_view.hpp"
#include "portapack.hpp"
#include "audio.hpp"
#include <cstring>
namespace ui::external_app::neptun_indicator {
namespace pv=neptun_indicator::presentation;
namespace nu=neptun_indicator::numeric;
// One named compact reset value, not a full copy of the IPC presentation.
static __attribute__((noipa)) const cr::Record& empty_record(){return cr::empty();}
static Rect rect(geom::Region r){return {Coord(r.x),Coord(r.y),Dim(r.w),Dim(r.h)};}
static void label(char* out,size_t cap,std::string_view s){
    if(!cap)return;
    std::memset(out,0,cap);
    const size_t n=s.size()<cap-1?s.size():cap-1;
    for(size_t i=0;i<n;++i){const unsigned c=static_cast<unsigned char>(s[i]);out[i]=c>=32&&c<=126?char(c):'?';}
    if(s.size()>n&&n>=3){out[n-3]='.';out[n-2]='.';out[n-1]='.';}
    out[n]=0;
}
namespace met=neptun_indicator::meter_render;
void Meter::present(const cr::Record& v,uint16_t rails,uint16_t peaks){
    const auto& r=v.row;
    met::Frame next;
    next.available=v.quality()==model::c::Quality::Fresh&&(r.flags&pv::Fresh)&&!rails;
    const auto primary=next.available&&(r.flags&pv::PrimaryBar)?r.primary_count:0u;
    const auto secondary=next.available&&(r.flags&pv::SecondaryBar)?r.secondary_count:0u;
    if(primary>geom::segments||secondary>geom::segments)next.available=false;
    next.count[0]=next.available?uint8_t(primary):0;
    next.count[1]=next.available?uint8_t(secondary):0;
    next.db[0]=next.available?r.primary:pv::unavailable;
    next.db[1]=next.available?r.secondary:pv::unavailable;
    next.rails=rails;next.peaks=peaks;
    if(met::equal(next,desired_))return;
    desired_=next;set_dirty();
}
void Meter::paint(Painter& p){
    const auto r=screen_rect();
    if(r.width()!=240||r.height()!=30){paint_valid_=false;return;}
    // SDK paints an invalidated parent before its children, and clears the
    // parent's dirty flag only after child paint. Rebuild on that path.
    const bool full=!paint_valid_||(parent()&&parent()->dirty());
    if(full)p.fill_rectangle(r,Color::black());
    for(unsigned j=0;j<2;++j){
        const Color lit=j?Color::yellow():Color::green();
        const Color dim=j?Color::RGB(0x39331b):Color::RGB(0x193826);
        for(unsigned k=0;k<geom::segments;++k){
            const unsigned state=met::pixel(desired_,j,k);
            if(full||state!=met::pixel(painted_,j,k)){
                p.fill_rectangle(Rect{Coord(r.left()+4+3*k),Coord(r.top()+3+13*j),2,10},
                    state==3?Color::red():state==2?lit:state==1?dim:Color::dark_grey());
            }
        }
        if(full||met::text_changed(desired_,painted_,j)){
            char text[8];met::text(desired_,j,text);
            const Style s{font::fixed_5x8,Color::black(),desired_.rails?Color::red():desired_.available?lit:Color::grey()};
            p.draw_string(Point{Coord(r.left()+186),Coord(r.top()+4+13*j)},s,std::string_view{text,7});
        }
    }
    painted_=desired_;paint_valid_=true;
}
NativeView::NativeView(Actions actions):actions_{actions}{
    set_style(&small_);
    bind(profile_,geom::profile,22,true,bank_rotated);
    for(unsigned i=0;i<geom::visible_rows;++i){
        auto& row=rows_[i];
        bind(row.name,geom::name(i),int16_t(i*3),true);
        row.frequency.as_label();place(row.frequency,rect(geom::frequency(i)),heading_);
        bind(row.audio,geom::audio(i),int16_t(i*3+1));
        bind(row.enable,geom::enable(i),int16_t(i*3+2),false,bank_rotated);
        const auto area=geom::row(i);
        row.meter.set_parent_rect(Rect{0,Coord(area.y+14),240,30});add_child(&row.meter);
        clear(i);
    }
    LocalButton* buttons[]={&run_,&profiles_,&settings_};
    for(unsigned i=0;i<3;++i){
        const auto& d=neptun_indicator::widget_layout::footer[i];
        bind(*buttons[i],d.region(),d.id);
        buttons[i]->set_text(i==0?"START":i==1?"PROFILE":"SET");
    }
    profile_.set_text("NO PROFILE");
}
__attribute__((noipa)) void NativeView::bind(LocalButton& button,geom::Region r,int16_t id,bool heading,LocalButton::Rotate rotate){
    place_button(button,rect(r),id,heading?heading_:small_,this,selected,rotate);
}
void NativeView::selected(void* owner,LocalButton& b){static_cast<NativeView*>(owner)->dispatch(b);}
void NativeView::bank_rotated(void* owner,LocalButton& b,int32_t delta){
    auto& self=*static_cast<NativeView*>(owner);
    if(!delta||!self.actions_.request)return;
    if(b.id==22)self.actions_.request(self.actions_.context,delta>0?Command::BankNext:Command::BankPrev,0);
    else if(b.id>=0&&b.id<18&&self.rows_[unsigned(b.id)/3].initialized)
        self.actions_.request(self.actions_.context,delta>0?Command::AutoGain:Command::FixedGain,unsigned(b.id)/3);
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
    const Command cmd=id==18?Command::Run:id==19?Command::Settings:id==20?Command::Profiles:Command::Page;
    actions_.request(actions_.context,cmd,0);
}
std::string NativeView::title() const{return app_title();}
void NativeView::focus(){run_.focus();}
void NativeView::set_profile(std::string_view name,bool running,unsigned bank){
    if(bank<10)bank_=uint8_t(bank);
    char line[48];bank_prefix(line,bank_);
    label(line+4,sizeof line-4,name);profile_.set_text(line);
    if(running_!=running){running_=running;run_.set_text(running?"STOP":"START");}
}
__attribute__((noipa)) void NativeView::Row::set_initialized(bool value){
    initialized=value;
    name.set_focusable(value);audio.set_focusable(value);enable.set_focusable(value);
}
void NativeView::present(unsigned slot,std::string_view name,std::string_view range,bool enabled,bool audio,const cr::Record& record,uint16_t rails,uint16_t peaks,bool automatic){
    if(slot>=geom::visible_rows)return;
    auto& row=rows_[slot];char nm[16],fq[21];label(nm,sizeof nm,name);label(fq,sizeof fq,range);
    row.name.set_text(nm);row.frequency.set_text(fq);
    row.enable.set_text(enabled?(automatic?"AR":"ON"):"OFF");
    row.audio.set_text(audio?"SND":"MUT");
    if(!row.initialized)row.set_initialized(true);
    row.meter.present(enabled?record:empty_record(),enabled?rails:0,enabled?peaks:0);
}
void NativeView::clear(unsigned slot){
    if(slot>=geom::visible_rows)return;
    auto& row=rows_[slot];
    row.name.set_text("---");row.frequency.set("");
    row.audio.set_text("---");row.enable.set_text("OFF");
    row.set_initialized(false);
    row.meter.present(empty_record());
}
}
