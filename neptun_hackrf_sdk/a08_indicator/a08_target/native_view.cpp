#if !defined(NEPTUN_INDICATOR_VIEW_METHODS)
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
    // Only the initialized, NUL-terminated prefix reaches LocalButton.
    const size_t n=s.size()<cap-1?s.size():cap-1;
    for(size_t i=0;i<n;++i){const unsigned c=static_cast<unsigned char>(s[i]);out[i]=c>=32&&c<=126?char(c):'?';}
    if(s.size()>n&&n>=3){out[n-3]='.';out[n-2]='.';out[n-1]='.';}
    out[n]=0;
}
namespace met=neptun_indicator::meter_render;
void Meter::present(const cr::Record& v,uint16_t rails,MeterPeaks peaks,uint8_t guard){
#if !defined(NEPTUN_RF_CAL_ROLE)
    auto next=met::display_frame(v.row,v.quality()==model::c::Quality::Fresh,rails,peaks,guard);
    if((next.guard==255)!=(desired_.guard==255))paint_valid_=false;
#else
    const auto& r=v.row;
    met::Frame next;
    next.available=v.quality()==model::c::Quality::Fresh&&(r.flags&pv::Fresh)&&!rails;
    const auto primary=next.available&&(r.flags&pv::PrimaryBar)?r.primary_count:0u;
    auto secondary=next.available&&(r.flags&pv::SecondaryBar)?r.secondary_count:0u;
#if !defined(NEPTUN_RF_CAL_ROLE)
    // Display-only history. Preserve the current measurement and the
    // original bound check even when a flash is selected.
    if(secondary<=geom::segments&&(peaks&0x01000000u)&&next.available&&(r.flags&pv::SecondaryBar))
        secondary=(peaks>>16)&255u;
#endif
    if(primary>geom::segments||secondary>geom::segments)next.available=false;
    next.count[0]=next.available?uint8_t(primary):0;
    next.count[1]=next.available?uint8_t(secondary):0;
    next.db[0]=next.available?r.primary:pv::unavailable;
    next.db[1]=next.available?r.secondary:pv::unavailable;
    next.rails=rails;next.peaks=uint16_t(peaks);next.guard=guard;
#endif
    if(met::equal(next,desired_))return;
    desired_=next;set_dirty();
}
#if !defined(NEPTUN_RF_CAL_ROLE)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.meter_colors"),used))
static constexpr Color meter_colors[2][5]={{Color::dark_grey(),Color::RGB(0x193826),Color::green(),Color::red(),Color::red()},
                                      {Color::dark_grey(),Color::RGB(0x39331b),Color::yellow(),Color::red(),Color::red()}};
#endif
void Meter::paint(Painter& p){
    const auto r=screen_rect();
    if(r.width()!=240||r.height()!=30){paint_valid_=false;return;}
    // SDK paints an invalidated parent before its children, and clears the
    // parent's dirty flag only after child paint. Rebuild on that path.
#if defined(NEPTUN_RF_CAL_ROLE)
    const bool full=!paint_valid_||(parent()&&parent()->dirty());
#else
    auto* owner=paint_valid_?parent():nullptr;
    const bool full=!paint_valid_||(owner&&owner->dirty());
#endif
    if(full)p.fill_rectangle(r,Color::black());
    for(unsigned j=0;j<2;++j){
#if defined(NEPTUN_RF_CAL_ROLE)
        const Color lit=j?Color::yellow():Color::green();
        const Color dim=j?Color::RGB(0x39331b):Color::RGB(0x193826);
#else
        const auto* row_colors=meter_colors[j];
        const Color lit=row_colors[2];
#endif
#if defined(NEPTUN_RF_CAL_ROLE)
        for(unsigned k=0;k<geom::segments;++k){
#else
        static_assert(geom::segments==60,"same geometry as changed_span()");
        const auto next=met::row_word(desired_,j),prev=met::row_word(painted_,j);
        const auto span=met::peak_span(next,prev,full);
        for(unsigned k=span.first;k<span.last;++k){
#endif
#if defined(NEPTUN_RF_CAL_ROLE)
            const unsigned state=met::pixel(desired_,j,k);
            if(full||state!=met::pixel(painted_,j,k)){
#else
            const unsigned state=met::pixel_word(next,k);
            if(full||state!=met::pixel_word(prev,k)){
#endif
                p.fill_rectangle(Rect{Coord(r.left()+4+3*k),Coord(r.top()+3+13*j),2,10},
#if defined(NEPTUN_RF_CAL_ROLE)
                    state>=3?Color::red():state==2?lit:state==1?dim:Color::dark_grey());
#else
                    row_colors[state]);
#endif
            }
        }
#if defined(NEPTUN_RF_CAL_ROLE)
        if(full||met::text_changed(desired_,painted_,j)){
            char text[8];
            met::text(desired_,j,text);
#else
        char text[8];
        if(met::paint_label(desired_,full?nullptr:&painted_,j,text)){
#endif
            const Style s{font::fixed_5x8,Color::black(),desired_.rails?Color::red():desired_.available?lit:Color::grey()};
            p.draw_string(Point{Coord(r.left()+186),Coord(r.top()+4+13*j)},s,std::string_view{text,7});
        }
    }
    painted_=desired_;paint_valid_=true;
}
}
#endif
#if defined(NEPTUN_RF_CAL_ROLE) || defined(NEPTUN_INDICATOR_VIEW_METHODS)
namespace ui::external_app::neptun_indicator {
#if defined(NEPTUN_RF_CAL_ROLE)
NativeView::NativeView(Actions actions):actions_{actions}{
#else
#define NativeView ControllerView
void ControllerView::init_view(Actions actions){actions_=actions;
#endif
    set_style(&small_);
#if defined(NEPTUN_RF_CAL_ROLE)
    profile_.as_label();place(profile_,{4,4,232,24},heading_);
    profile_.set_text("RF CAL / PLAN.BIN");
    rows_[0].name.as_label();place(rows_[0].name,{4,34,232,20},small_);
    rows_[0].name.set_text("GLOBAL RECEIVER NOISE");
    rows_[0].frequency.as_label();place(rows_[0].frequency,{4,62,232,20},small_);
    rows_[0].frequency.set_text("CONNECT 50 OHM / NO RF INPUT");
    rows_[0].meter.set_parent_rect({0,100,240,30});add_child(&rows_[0].meter);
    rows_[1].frequency.as_label();place(rows_[1].frequency,{4,150,232,20},small_);
    rows_[1].frequency.set_text("MEASURED PLAN REQUIRED");
    place_button(footer_[0],{4,240,232,32},18,heading_,this,selected);
    footer_[0].set_text("START CAL");
#else
    namespace wl=neptun_indicator::widget_layout;
    bind(profile_,geom::profile,22,bank_rotated);
    for(unsigned i=0;i<geom::visible_rows;++i){
        auto& row=rows_[i];
        bind(row.name,wl::channel_name(i),int16_t(i*3));
        row.frequency.as_label();place(*this,row.frequency,rect(wl::channel_range(i)),small_);
        bind(row.audio,wl::channel_audio(i),int16_t(i*3+1),bank_rotated);
        bind(row.enable,wl::channel_enable(i),int16_t(i*3+2),bank_rotated);
        const auto area=geom::row(i);
        row.meter.set_parent_rect(Rect{0,Coord(area.y+14),240,30});add_child(&row.meter);
        clear(i);
    }
    for(unsigned i=0;i<3;++i){
        const auto& d=neptun_indicator::widget_layout::footer[i];
        auto& button=footer_[i];
        bind(button,d.region(),d.id);
        button.set_tinted_text(i==0?"START":i==1?"PROFILE":"SET",LocalButton::Yellow);
    }
    profile_.set_text("NO PROFILE");
#endif
}
#if !defined(NEPTUN_RF_CAL_ROLE)
__attribute__((noipa)) void NativeView::bind(LocalButton& button,geom::Region r,int16_t id,LocalButton::Rotate rotate){
    place_button(*this,button,rect(r),id,small_,this,selected,rotate);
}
#endif
void NativeView::selected(void* owner,LocalButton& b){static_cast<NativeView*>(owner)->dispatch(b);}
#if !defined(NEPTUN_RF_CAL_ROLE)
// The caller bounds native row IDs to 0..17; (id*11)>>5 == id/3 there.
constexpr bool row_slot_exact(){
    for(unsigned id=0;id<18;++id)if(((id*11u)>>5)!=id/3u)return false;
    return true;
}
static_assert(row_slot_exact(),"every displayed button route is preserved");
void NativeView::bank_rotated(void* owner,LocalButton& b,int32_t delta){
    auto& self=*static_cast<NativeView*>(owner);
    if(!delta||!self.actions_.request)return;
    if(b.id==22)self.actions_.request(self.actions_.context,delta>0?Command::BankNext:Command::BankPrev,0);
    else if(b.id>=0&&b.id<18){
        const unsigned id=unsigned(b.id),slot=(id*11u)>>5;
        if(!self.rows_[slot].initialized)return;
        const bool guard=id-slot*3u==1;
        self.actions_.request(self.actions_.context,guard?(delta>0?Command::GuardUp:Command::GuardDown):
            (delta>0?Command::AutoGain:Command::FixedGain),slot);
    }
}
#endif
void NativeView::dispatch(LocalButton& b){
#if defined(NEPTUN_RF_CAL_ROLE)
    if(actions_.request&&b.id==18)actions_.request(actions_.context,Command::Run,0);
#else
    if(!actions_.request||b.id<0||b.id>22)return;
    const unsigned id=unsigned(b.id);
    if(id<18){
        const unsigned slot=(id*11u)>>5;
        if(!rows_[slot].initialized)return;
        const unsigned key=id-slot*3u;
        actions_.request(actions_.context,key==0?Command::Select:key==1?Command::Audio:Command::Enable,slot);
        return;
    }
    const Command cmd=id==18?Command::Run:id==19?Command::Settings:id==20?Command::Profiles:Command::Page;
    actions_.request(actions_.context,cmd,0);
#endif
}
#if defined(NEPTUN_RF_CAL_ROLE)
std::string NativeView::title() const{return app_title();}
#endif
#if defined(NEPTUN_RF_CAL_ROLE)
void NativeView::focus(){run_button().focus();}
#else
void NativeView::focus_view(){run_button().focus();}
#endif
void NativeView::set_profile(std::string_view name,bool running,unsigned bank){
#if defined(NEPTUN_RF_CAL_ROLE)
    (void)bank;profile_.set_text(name);
    if(running_!=running){running_=running;run_button().set_text(running?"STOP CAL":"START CAL");}
#else
    if(bank<10)bank_=uint8_t(bank);
    char line[48];bank_prefix(line,bank_);
    label(line+4,sizeof line-4,name);profile_.set_text(line);
    if(running_!=running){running_=running;run_button().set_text(running?"STOP":"START");}
#endif
}
#if !defined(NEPTUN_RF_CAL_ROLE)
__attribute__((noipa)) void NativeView::Row::set_initialized(bool value){
    initialized=value;
    name.set_focusable(value);audio.set_focusable(value);enable.set_focusable(value);
}
void NativeView::present_metadata(unsigned slot,std::string_view name,std::string_view range,bool enabled,bool audio,bool automatic,uint8_t guard,bool initialized){
    if(slot>=geom::visible_rows)return;
    auto& row=rows_[slot];char nm[16];
    if(initialized){label(nm,sizeof nm,name);row.name.set_text(nm);}
    else row.name.set_tinted_text("---",LocalButton::Cyan);
    // Exact range is already ASCII and at most 21 glyphs.
    row.frequency.set_text(range);
    row.enable.set_tinted_text(enabled?(automatic?"AR":"ON"):"OFF",enabled?LocalButton::Green:LocalButton::Red);
    row.audio.set_tinted_text(audio?(guard?"ALM":"SND"):initialized?"MUT":"---",audio?LocalButton::Green:LocalButton::Gray);
    if(!initialized||!row.initialized)row.set_initialized(initialized);
}
void NativeView::clear(unsigned slot){
    if(slot>=geom::visible_rows)return;
    present_metadata(slot,{}, {},false,false,false,0,false);
    rows_[slot].meter.present(empty_record());
}
#endif
}
#if !defined(NEPTUN_RF_CAL_ROLE)
#undef NativeView
#endif
#endif
