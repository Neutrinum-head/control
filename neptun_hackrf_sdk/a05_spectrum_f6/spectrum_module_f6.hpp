// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <cstddef>
#include <limits>

namespace neptun_module {
// Exact coordinates for the existing power-of-two FFT sizes.
// A coordinate unit is 1/2048 Hz, not a claim of RF accuracy.
using Frequency = int64_t;
constexpr Frequency units=2048;
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
using TileIndex=uint32_t;
#else
using TileIndex=uint64_t;
#endif
struct Tile {
    int64_t low_hz{},high_hz{},center_hz{};
    unsigned first{},end{};
};
// Geometry only: caller supplies permissible tuning domain and usable band.
// No table indexed by tile count. Physical coverage must be checked upstream.
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
// PRALINE physical coordinates are exact multiples of 500 Hz at tile
// centers/edges. Local FFT phase is exact Q7 (1/128 Hz).
class Grid {
public:
    __attribute__((noipa)) bool configure_praline(uint32_t lo,uint32_t hi,
                   uint32_t rate,unsigned fft,uint32_t usable){
        count_=0;
        if(hi<=lo||hi>7100000u||!rate||rate>20000000u||
           !usable||usable>rate||rate%1000u||usable%1000u||
           fft<256u||fft>2048u||(fft&(fft-1u)))return false;
        const uint32_t w=usable/1000u,fs=rate/1000u;
        const uint32_t numerator=w*fft,used=numerator/fs;
        const uint32_t phase=(rate<<3u)/(fft>>8u);
        if(numerator-used*fs||phase%16u)return false;
        const uint32_t span=hi-lo,whole=(span-1u)/w;
        lo_=lo;hi_=hi;width_=w;fft_=fft;step_=phase/16u;
        edge_=int32_t(lo*2u)-int32_t(w-1u-(span-1u-whole*w));
        first_=(fft-used+1u)/2u;end_=first_+used;count_=whole+1u;return true;
    }
    TileIndex count() const{return count_;}
    unsigned fft() const{return fft_;}
    Frequency low() const{return Frequency(lo_)*2048000u;}
    Frequency high() const{return Frequency(hi_)*2048000u;}
    Frequency step() const{return Frequency(step_)<<4;}
    Frequency bin(const Tile& t,unsigned k) const{
        return t.center_hz*units+(int64_t(k)-int64_t(fft_/2))*step();
    }
    // Compact bin identity: high bits identify the measured tile, low 11
    // bits the original FFT bin. Local signed Q7 product is bounded by Fs/2.
    __attribute__((noipa)) Frequency key_frequency(uint32_t key)const{
        const unsigned i=key>>11u,k=key&2047u;
        if(i>=count_||k>=fft_)return 0;
        const int32_t local=(int32_t(k)-int32_t(fft_/2u))*int32_t(step_);
        return Frequency(center2(i))*1024000u+Frequency(local)*16;
    }
    int32_t center2(unsigned i) const{return edge_+int32_t(i*width_*2u+width_);}
    // Caller has a valid index; clip a half-kHz boundary to this local FFT.
    __attribute__((noipa)) unsigned lower2(int32_t center,int32_t edge) const{
        const int32_t offset=edge-center;
        // All supported sample rates <=20MHz; clamp before multiplication.
        if(offset<=-20000)return 0;
        if(offset>=20000)return fft_;
        const uint32_t mid=step_*(fft_/2u);
        const int32_t d=offset*64000;
        if(d<0&&uint32_t(-d)>=mid)return 0;
        if(d>=0&&uint32_t(d)>=mid)return fft_;
        const uint32_t x=mid+uint32_t(d);
        return (x+step_-1u)/step_;
    }
    __attribute__((noipa)) bool tile(TileIndex i,Tile& t) const{
        if(i>=count_)return false;
        const int32_t center=center2(unsigned(i)),a=center-int32_t(width_),b=center+int32_t(width_);
        const int32_t lo=int32_t(lo_*2u),hi=int32_t(hi_*2u);
        const int32_t l=a<lo?lo:a,h=b>hi?hi:b;
        t.low_hz=int64_t(l)*500;t.high_hz=int64_t(h)*500;t.center_hz=int64_t(center)*500;
        t.first=l==a?first_:lower2(center,l);t.end=h==b?end_:lower2(center,h);
        return l<h&&t.first<=t.end;
    }
    bool same_geometry(const Grid& o)const{
        return lo_==o.lo_&&hi_==o.hi_&&width_==o.width_&&step_==o.step_&&count_==o.count_&&edge_==o.edge_&&fft_==o.fft_&&first_==o.first_&&end_==o.end_;
    }
    bool center(TileIndex i,int64_t& hz)const{if(i>=count_)return false;hz=int64_t(center2(unsigned(i)))*500;return true;}
    uint32_t step_q7() const{return step_;}
    uint32_t low_khz() const{return lo_;}
    uint32_t high_khz() const{return hi_;}
private:
    uint32_t lo_{},hi_{},width_{},step_{},count_{};
    int32_t edge_{};
    unsigned fft_{},first_{},end_{};
};
#else
class Grid {
public:
    __attribute__((noipa)) bool configure(int64_t lo,int64_t hi,int64_t domain_hi,
                   uint32_t sample_rate,unsigned fft,uint32_t usable_width){
        count_=0;
        if(lo<0||hi<=lo||hi>domain_hi||
           domain_hi>std::numeric_limits<int64_t>::max()/units-int64_t(UINT32_MAX)||
           !sample_rate||fft<2||fft%2||!usable_width||usable_width>sample_rate)return false;
        const Frequency fs=Frequency(sample_rate)*units;
        if(fs%fft)return false;
        const Frequency step=fs/fft;
        if((Frequency(usable_width)*units)%step)return false;
        const uint64_t span=uint64_t(hi-lo);
        const uint64_t count=1+(span-1)/usable_width;
        const int64_t excess=int64_t(count*usable_width-span);
        low_=lo;high_=hi;width_=usable_width;fft_=fft;step_=step;
        edge_=lo-(excess+1)/2; // keep integer center inside even a 1 Hz interval
        count_=count;return true;
    }
    // Exact local kHz grid; general configure remains available unchanged.
    // Device inputs are integer kHz endpoints/rates/widths and FFT256..2048.
    __attribute__((noipa)) bool configure_praline(uint32_t lo,uint32_t hi,
                  uint32_t rate,unsigned fft,uint32_t usable){
        count_=0;
        if(hi<=lo||hi>7100000u||!rate||rate>20000000u||
           !usable||usable>rate||rate%1000u||usable%1000u||
           fft<256u||fft>2048u||(fft&(fft-1u)))return false;
        const uint32_t w=usable/1000u,fs=rate/1000u;
        if((w*fft)%fs)return false;
        const uint32_t span=hi-lo,tiles=1u+(span-1u)/w;
        const uint32_t excess=w-1u-(span-1u)%w;
        low_=int64_t(lo)*1000;high_=int64_t(hi)*1000;
        width_=usable;fft_=fft;step_=(rate<<3u)/(fft>>8u);
        edge_=low_-int64_t(excess*500u);count_=tiles;return true;
    }
    uint64_t count() const{return count_;}
    unsigned fft() const{return fft_;}
    Frequency low() const{return low_*units;}
    Frequency high() const{return high_*units;}
    Frequency step() const{return step_;}
    bool same_geometry(const Grid& o)const{
        return low_==o.low_&&high_==o.high_&&edge_==o.edge_&&count_==o.count_&&width_==o.width_&&fft_==o.fft_&&step_==o.step_;
    }
    Frequency bin(const Tile& t,unsigned k) const{
        return t.center_hz*units+(int64_t(k)-int64_t(fft_/2))*step_;
    }
    __attribute__((noipa)) bool tile(uint64_t i,Tile& t) const{
        if(i>=count_)return false;
        const int64_t edge=edge_+int64_t(i*width_);
        t.low_hz=edge<low_?low_:edge;
        t.high_hz=edge+width_>high_?high_:edge+width_;
        t.center_hz=edge+width_/2;
        t.first=lower(t,t.low_hz*units);t.end=lower(t,t.high_hz*units);
        return t.low_hz<t.high_hz&&t.first<=t.end;
    }
    bool center(uint64_t i,int64_t& hz)const{Tile t{};if(!tile(i,t))return false;hz=t.center_hz;return true;}
private:
    __attribute__((noipa)) unsigned lower(const Tile& t,Frequency hz) const{
        unsigned lo=0,hi=fft_;
        while(lo<hi){
            const unsigned mid=lo+(hi-lo)/2;
            if(bin(t,mid)<hz)lo=mid+1;else hi=mid;
        }
        return lo;
    }
    int64_t low_{},high_{},edge_{};
    uint64_t count_{};
    uint32_t width_{};
    unsigned fft_{};
    Frequency step_{};
};
#endif
using RunConsumer=void(*)(void*,size_t,unsigned,uint8_t);
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
// Shared exact phase progression. View bounds are integral kHz, width 205.
// Clip in local Q7 before phase generation; no 64-bit math in projection.
// Internal pre-clipped kernel. Both adapters prove the half-open crop before entry.
__attribute__((noipa)) inline void project_clipped_runs(const Grid& g,uint32_t lo,uint32_t hi,
    int32_t center,unsigned first,unsigned start,unsigned end,const uint8_t* bins,void* context,RunConsumer emit){
    if(start>=end)return;
    const uint32_t step=g.step_q7();
    const int32_t local=(int32_t(start)-int32_t(g.fft()/2u))*int32_t(step)+int32_t((center&1)*64000);
    int32_t khz=(center/2)+local/128000;int32_t sub=local%128000;
    if(sub<0){--khz;sub+=128000;}
    const uint32_t extent=hi-lo,inc=step*205u;
    const uint32_t scaled_sub=uint32_t(sub)*205u;
    uint32_t q=(uint32_t(khz)-lo)*205u+scaled_sub/128000u,r=scaled_sub%128000u;
    const uint32_t dq=inc/128000u,dr=inc%128000u;
    unsigned col=q/extent,peak=start;uint32_t edge=(col+1u)*extent;
    for(unsigned k=start+1;k<end;++k){
        q+=dq;r+=dr;if(r>=128000u){r-=128000u;++q;}
        if(q>=edge){emit(context,col,peak-first,bins[peak-first]);
            do{++col;edge+=extent;}while(q>=edge);
            peak=k;
        }else if(bins[k-first]>bins[peak-first])peak=k;
    }
    emit(context,col,peak-first,bins[peak-first]);
}
__attribute__((noipa)) inline void project_key_runs(const Grid& g,uint32_t lo,uint32_t hi,
    unsigned index,unsigned first,const uint8_t* bins,unsigned n,void* context,RunConsumer emit){
    if(!bins||!n||hi<=lo||hi>7100000u||index>=g.count()||first>g.fft()||n>g.fft()-first)return;
    const int32_t center=g.center2(index);
    const unsigned a=g.lower2(center,int32_t(lo*2u)),b=g.lower2(center,int32_t(hi*2u));
    const unsigned start=first>a?first:a,end=first+n<b?first+n:b;
    project_clipped_runs(g,lo,hi,center,first,start,end,bins,context,emit);
}
#endif
struct Column {
    Frequency frequency{};
    uint32_t generation{};
    uint8_t level{}; // existing 0..80 encoding; 0 is measurement floor
    bool valid{};
};
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
struct StoredColumn {
    uint32_t key{},generation{};
    uint8_t level{};
    bool valid{};
};
#else
using StoredColumn=Column;
#endif
struct Peak {
    Column sample{};
    size_t column{};
};
// Caller owns storage sized to actual display geometry. Only validated FFT
// tiles may enter this class. No IO, tuning, IPC, allocation or export.
class Trace {
public:
    __attribute__((noipa)) bool configure(const Grid& grid,StoredColumn* columns,size_t width){
        collecting_=false;columns_=nullptr;width_=0;complete_=false;generation_=0;
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
        // A valid PRALINE Grid is bounded by 7.1 GHz and 205 columns:
        // 7100000 * 2048000 * 205 < UINT64_MAX, by construction.
        if(width!=205||!grid.count()||grid.count()>(1u<<21)||!columns)return false;
#else
        if(!grid.count()||!columns||!width||
           uint64_t(width)>UINT64_MAX/uint64_t(grid.high()-grid.low()))return false;
#endif
        grid_=grid;columns_=columns;width_=width;plan_valid_=false;
        for(size_t i=0;i<width_;++i)columns_[i]=StoredColumn{};
        return true;
    }
    __attribute__((noipa)) bool begin_pass(){
        if(!columns_||collecting_)return false;
        if(generation_==UINT32_MAX){
            for(size_t i=0;i<width_;++i)columns_[i]=StoredColumn{};
            generation_=0;
        }
        ++generation_;next_=0;cursor_=0;pending_=StoredColumn{};plan_valid_=false;
        collecting_=true;complete_=false;return true;
    }
    // The plan is owned by Trace, scoped to the current pass and next tile.
    // Only the validated current index can obtain a plan. Never accept an
    // externally supplied Tile as proof of geometry.
    __attribute__((noipa)) const Tile* prepare(TileIndex index){
        if(!collecting_||index!=next_)return nullptr;
        if(!plan_valid_){if(!grid_.tile(index,plan_))return nullptr;plan_valid_=true;}
        return &plan_;
    }
    __attribute__((noipa)) bool accept(TileIndex index,const uint8_t* values,size_t count){
        if(!values||count!=grid_.fft())return false;
        const Tile* plan=prepare(index);
        if(!plan)return false;
        const Tile& t=*plan;
        // Reject a bad frame before changing any visible column.
        for(size_t i=0;i<count;++i)if(values[i]>80)return false;
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
        if(t.first<t.end){
            RunContext ctx{this,uint32_t(index)*2048u+t.first};
            project_clipped_runs(grid_,grid_.low_khz(),grid_.high_khz(),
                grid_.center2(unsigned(index)),t.first,t.first,t.end,values+t.first,&ctx,accept_run);
        }
#else
        const Frequency low=grid_.low();
        const uint64_t span=uint64_t(grid_.high()-low);
        // A whole monotonic run of bins maps to one column. Compute its
        // boundary once, then find the first maximum using only byte loads.
        // Preserve the exact half-open mapping, ties and pending column.
        const auto scaled=[&](unsigned k){return uint64_t(grid_.bin(t,k)-low)*width_;};
        if(t.first<t.end){
            const uint64_t last=scaled(t.end-1);
            for(unsigned k=t.first;k<t.end;){
                const uint64_t first=scaled(k);
                size_t target=cursor_;
                while(target+1<width_&&first>=span*(target+1))++target;
                commit_until(target);
                unsigned end=t.end;
                if(target+1<width_){
                    const uint64_t boundary=span*(target+1);
                    if(last>=boundary){
                        unsigned lo=k+1,hi=end;
                        while(lo<hi){
                            const unsigned mid=lo+(hi-lo)/2;
                            if(scaled(mid)<boundary)lo=mid+1;else hi=mid;
                        }
                        end=lo;
                    }
                }
                unsigned peak=k;
                for(unsigned j=k+1;j<end;++j)if(values[j]>values[peak])peak=j;
                const uint8_t level=values[peak];
                if(!pending_.valid||level>pending_.level){
                    pending_.frequency=grid_.bin(t,peak);pending_.level=level;pending_.valid=true;
                }
                k=end;
            }
        }
#endif
        plan_valid_=false;++next_;
        if(next_==grid_.count()){
            commit_until(width_);collecting_=false;complete_=true;
        }
        return true;
    }
    // STOP at a safe transaction boundary: retain displayed data; never
    // advertise an incomplete pass as a complete measurement.
    void freeze(){
        plan_valid_=false;
        if(collecting_){pending_=StoredColumn{};collecting_=false;complete_=false;}
    }
    bool geometry_matches(const Grid& g)const{return grid_.same_geometry(g);}
    bool collecting() const{return collecting_;}
    bool complete() const{return complete_;}
    uint32_t generation() const{return generation_;}
    size_t width() const{return width_;}
    const StoredColumn* columns() const{return columns_;}
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
    __attribute__((noipa)) bool read_column(unsigned x,Column& out)const{
        if(!columns_||x>=width_)return false;
        const auto& c=columns_[x];
        out.frequency=c.valid?grid_.key_frequency(c.key):0;
        out.generation=c.generation;out.level=c.level;out.valid=c.valid;
        return c.valid;
    }
    __attribute__((noipa)) bool peak(Peak& p) const{
        size_t best=width_;
        for(size_t i=0;i<width_;++i){
            if(columns_[i].valid&&(best==width_||columns_[i].level>columns_[best].level))best=i;
        }
        if(best==width_)return false;
        p.column=best;return read_column(best,p.sample);
    }
#else
    __attribute__((noipa)) bool peak(Peak& p) const{
        bool found=false;
        for(size_t i=0;i<width_;++i){
            const Column& c=columns_[i];
            if(c.valid&&(!found||c.level>p.sample.level)){
                p.sample=c;p.column=i;found=true;
            }
        }
        return found;
    }
#endif
private:
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
    struct RunContext {Trace* trace;uint32_t base;};
    static void accept_run(void* opaque,size_t target,unsigned peak,uint8_t level){
        auto& c=*static_cast<RunContext*>(opaque);auto& self=*c.trace;
        self.commit_until(target);
        if(!self.pending_.valid||level>self.pending_.level){
            self.pending_.key=c.base+peak;
            self.pending_.level=level;self.pending_.valid=true;
        }
    }
#endif
    void commit_until(size_t target){
        while(cursor_<target){
            pending_.generation=generation_;columns_[cursor_]=pending_;
            ++cursor_;pending_=StoredColumn{};
        }
    }
    Grid grid_{};
    StoredColumn* columns_{};
    size_t width_{},cursor_{};
    TileIndex next_{};
    uint32_t generation_{};
    StoredColumn pending_{};
    Tile plan_{};
    bool collecting_{},complete_{},plan_valid_{};
};
struct Layout {
    unsigned top{},height{},plot_x{},plot_y{},plot_width{},plot_height{};
};
// Application area excludes the native top bar. Layout depends on real
// font and panel dimensions, not a fixed number of channels.
inline bool layout(unsigned width,unsigned height,unsigned footer,
                   unsigned visible,unsigned index,unsigned font_w,unsigned font_h,
                   Layout& out){
    if(!visible||index>=visible||!font_w||!font_h||footer>=height)return false;
    const uint64_t left=uint64_t(font_w)*3+2,annotations=uint64_t(font_h)*2+2;
    const uint64_t area=height-footer;
    const unsigned top=unsigned(area*index/visible);
    const unsigned bottom=unsigned(area*(uint64_t(index)+1)/visible);
    const unsigned h=bottom-top;
    if(width<=left+1||h<=annotations+1)return false;
    out.top=top;out.height=h;out.plot_x=unsigned(left);
    out.plot_y=top+unsigned(annotations);
    out.plot_width=width-out.plot_x-1;out.plot_height=h-unsigned(annotations)-1;
    return true;
}
}
