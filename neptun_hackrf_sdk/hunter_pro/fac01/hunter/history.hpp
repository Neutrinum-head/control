// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "p02_protocol.hpp"
#include "range_plan.hpp"
#include "rx_plan.hpp"
#include <cstddef>
#include <cstring>
#include <type_traits>
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::hunter_pro::p03 {
#else
namespace hunter_pro::p03 {
#endif
// The M0 does not rebuild events from raw measurements. Selection and ignore
// are local display policy, indexed by the stable append-only M4 table.
struct Selection {
    unsigned selected=0;uint32_t ignored=0;
    void reset(){selected=0;ignored=0;}
    bool is_ignored(unsigned i)const{return i<32&&(ignored&(uint32_t(1)<<i));}
    bool toggle(unsigned count){if(selected>=count||selected>=32)return false;ignored^=uint32_t(1)<<selected;return true;}
    void move(int delta,unsigned count){const int64_t n=int64_t(selected)+delta;selected=!count||n<0?0:n>=count?count-1:unsigned(n);}
};
struct Settings {
    uint32_t start,end,step,merge;
    unsigned threshold,lna,vga,amp,att,baseline;
    __attribute__((noinline,noipa)) Settings(){
        volatile Settings* s=this;s->start=97000;s->end=107000;s->step=100;s->merge=500;
        s->threshold=12;s->lna=24;s->vga=20;s->amp=0;s->att=0;s->baseline=0;
    }
    bool same(const Settings& o)const{return start==o.start&&end==o.end&&step==o.step&&merge==o.merge&&threshold==o.threshold&&lna==o.lna&&vga==o.vga&&amp==o.amp&&att==o.att&&baseline==o.baseline;}
    bool valid()const{return hunter_f6::valid_range(start,end)&&step>=1&&step<=1000000&&merge<=10000&&threshold>=1&&threshold<=80&&lna<=40&&lna%8==0&&vga<=62&&vga%2==0&&amp<=1&&att<=120&&baseline<=1;}
};
// Fixed display-band presets. Frequency membership is not protocol identification.
constexpr uint32_t filter_all=15u;
__attribute__((noinline,noipa)) inline bool band_hidden(uint32_t khz,uint32_t mask){
    if(!mask)return false;
    for(unsigned i=0;i<10;++i){
        const unsigned bit=i==0?1:i<7?2:i==7?4:8;
        if(!(mask&bit))continue;
        const auto& r=neptun_f92::preset_bands[i];
        if(khz>=r.lo&&khz<r.hi)return true;
    }
    return false;
}
static_assert(sizeof(unsigned)==4 && sizeof(Settings)==40 && std::is_standard_layout<Settings>::value,"settings field shape");
struct Dial {uint8_t offset,stride;uint16_t limit;};
__attribute__((section(".rodata.ui.external_app.neptun_ui_lab.dials")))
static constexpr Dial dials[]={
    {offsetof(Settings,start),0,0},{offsetof(Settings,end),0,0},{offsetof(Settings,step),10,0},
    {offsetof(Settings,threshold),1,80},{offsetof(Settings,lna),8,40},{offsetof(Settings,vga),2,62},
    {offsetof(Settings,amp),1,1},{offsetof(Settings,att),1,120},{offsetof(Settings,merge),10,10000},
    {offsetof(Settings,baseline),1,1}
};
inline uint32_t field_value(const Settings& s,unsigned i){
    uint32_t v;std::memcpy(&v,reinterpret_cast<const unsigned char*>(&s)+dials[i].offset,4);return v;
}
__attribute__((noinline,noipa)) inline bool adjust_field(Settings& s,unsigned i,int delta){
    const Dial& d=dials[i];const auto old=field_value(s,i);
    const uint32_t hi=i<2?hunter_f6::max_khz-unsigned(i==0):i==2?1000000u:d.limit;
    const uint32_t lo=i<2?hunter_f6::min_khz+i:unsigned(i<4);
    const int64_t n=int64_t(old)+int64_t(delta)*(i<2?s.step:d.stride);
    const uint32_t v=n<lo?lo:n>hi?hi:uint32_t(n);
    std::memcpy(reinterpret_cast<unsigned char*>(&s)+d.offset,&v,4);return v!=old;
}
struct Editor {
    Settings active{},draft{};uint32_t active_filters=0,draft_filters=0;unsigned field=0;bool open=false;
    void begin(){draft=active;draft_filters=active_filters;field=0;open=true;}
    void select(int delta){const int64_t n=int64_t(field)+delta;field=n<0?0:n>13?13:unsigned(n);}
    static uint32_t clamp(int64_t x,uint32_t lo,uint32_t hi){return x<int64_t(lo)?lo:x>int64_t(hi)?hi:uint32_t(x);}
    void set_freq(unsigned f,int64_t khz){
        if(f==0)draft.start=clamp(khz,hunter_f6::min_khz,hunter_f6::max_khz-1);
        else if(f==1)draft.end=clamp(khz,hunter_f6::min_khz+1,hunter_f6::max_khz);
        else if(f==2)draft.step=clamp(khz,1,1000000);
    }
    void toggle_filter(){if(open&&field>=10&&field<=13)draft_filters^=1u<<(field-10);}
    bool valid()const{return draft.valid()&&!(draft_filters&~filter_all);}
    void adjust(int delta){if(!open)return;if(field>=10){if(field<=13&&delta){const uint32_t bit=1u<<(field-10);if(delta>0)draft_filters|=bit;else draft_filters&=~bit;}return;}
        adjust_field(draft,field,delta);
    }
    bool apply(){if(!open||!valid())return false;active=draft;active_filters=draft_filters;open=false;return true;}
    void cancel(){draft=active;draft_filters=active_filters;open=false;}
};
// Full non-learning sweep rate: kHz / ms == MHz/s.
inline uint32_t sweep_rate(uint32_t lo,uint32_t hi,uint32_t ms){
    return hi>lo&&ms?(hi-lo)/ms:0;
}
// Display-only micro-kernel: validated window, lo <= khz <= hi, lo < hi.
constexpr unsigned board_width=230;
static_assert(hunter_f6::max_khz<=UINT32_MAX/(board_width-1),"column numerator must fit uint32");
inline unsigned board_column(uint32_t khz,uint32_t lo,uint32_t hi){
    return unsigned((khz-lo)*uint32_t(board_width-1)/(hi-lo));
}
struct BoardColumn{uint8_t height=0,kind=0;};
static_assert(sizeof(BoardColumn)==2,"compact column");
inline bool board_column_changed(BoardColumn a,BoardColumn b,bool repaint_all){
    return repaint_all||a.height!=b.height||a.kind!=b.kind;
}
struct Trace{
    static constexpr unsigned width=board_width;
    int16_t points[width],threshold[width];
    void clear(){for(unsigned x=0;x<width;++x){points[x]=INT16_MIN;threshold[x]=INT16_MIN;}}
    bool ingest(const p02::Status& r,const hunter_f6::Slice& s,uint32_t lo,uint32_t hi){
        if(!r.raw_valid||hi<=lo||s.hi<=s.lo||s.lo<lo||s.hi>hi)return false;
        unsigned a=unsigned(uint64_t(s.lo-lo)*width/(hi-lo));
        unsigned b=unsigned((uint64_t(s.hi-lo)*width+hi-lo-1)/(hi-lo));if(b>width)b=width;
        bool changed=false;
        for(unsigned x=a;x<b;++x){
            unsigned j=(x-a)*p02::background_cells/(b-a);if(j>=p02::background_cells)j=p02::background_cells-1;
            const int bg=r.background_cdb[j],thr=r.threshold_cdb[j];
            // 3 dB display-only hysteresis, never used as a detection threshold.
            const int db=bg-points[x],dt=thr-threshold[x];
            if(points[x]==INT16_MIN||db>=300||db<=-300||dt>=300||dt<=-300){points[x]=int16_t(bg);threshold[x]=int16_t(thr);changed=true;}
        }
        return changed;
    }
};
}
