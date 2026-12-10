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
struct Tile {
    int64_t low_hz{},high_hz{},center_hz{};
    unsigned first{},end{};
};
// Geometry only: caller supplies permissible tuning domain and usable band.
// No table indexed by tile count. Physical coverage must be checked upstream.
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
        count_=count;cache_bounds();return true;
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
        edge_=low_-int64_t(excess*500u);count_=tiles;cache_bounds();return true;
    }
    uint64_t count() const{return count_;}
    unsigned fft() const{return fft_;}
    Frequency low() const{return low_*units;}
    Frequency high() const{return high_*units;}
    Frequency step() const{return step_;}
    Frequency bin(const Tile& t,unsigned k) const{
        return t.center_hz*units+(int64_t(k)-int64_t(fft_/2))*step_;
    }
    __attribute__((noipa)) bool tile(uint64_t i,Tile& t) const{
        if(i>=count_)return false;
        const int64_t edge=edge_+int64_t(i*width_);
        t.low_hz=edge<low_?low_:edge;
        t.high_hz=edge+width_>high_?high_:edge+width_;
        t.center_hz=edge+width_/2;
        // All interior tiles have the same relative bin geometry. Only
        // the first/last tile may be clipped by the requested interval.
        t.first=i?full_first_:edge_first_;
        t.end=i==count_-1?edge_end_:full_end_;
        return t.low_hz<t.high_hz&&t.first<=t.end;
    }
private:
    __attribute__((noipa)) void cache_bounds(){
        // Evaluate the same lower-bound search once in tile-local Hz.
        // Translation leaves exact 1/2048-Hz coordinates unchanged.
        Tile local{};local.center_hz=width_/2;
        full_first_=lower(local,0);
        full_end_=lower(local,Frequency(width_)*units);
        edge_first_=lower(local,(low_-edge_)*units);
        const int64_t tail=high_-(edge_+int64_t((count_-1)*width_));
        edge_end_=lower(local,tail*units);
    }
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
    unsigned full_first_{},full_end_{},edge_first_{},edge_end_{};
};
struct Column {
    Frequency frequency{};
    uint32_t generation{};
    uint8_t level{}; // existing 0..80 encoding; 0 is measurement floor
    bool valid{};
};
struct Peak {
    Column sample{};
    size_t column{};
};
// Caller owns storage sized to actual display geometry. Only validated FFT
// tiles may enter this class. No IO, tuning, IPC, allocation or export.
class Trace {
public:
    __attribute__((noipa)) bool configure(const Grid& grid,Column* columns,size_t width){
        collecting_=false;columns_=nullptr;width_=0;complete_=false;generation_=0;
        if(!grid.count()||!columns||!width||
           uint64_t(width)>UINT64_MAX/uint64_t(grid.high()-grid.low()))return false;
        grid_=grid;columns_=columns;width_=width;
        for(size_t i=0;i<width_;++i)columns_[i]=Column{};
        return true;
    }
    __attribute__((noipa)) bool begin_pass(){
        if(!columns_||collecting_)return false;
        if(generation_==UINT32_MAX){
            for(size_t i=0;i<width_;++i)columns_[i]=Column{};
            generation_=0;
        }
        ++generation_;next_=0;cursor_=0;pending_=Column{};
        collecting_=true;complete_=false;return true;
    }
    __attribute__((noipa)) bool accept(uint64_t index,const uint8_t* values,size_t count){
        Tile t{};
        if(!collecting_||index!=next_||!grid_.tile(index,t)||
           !values||count!=grid_.fft())return false;
        // Reject a bad frame before changing any visible column.
        for(size_t i=0;i<count;++i)if(values[i]>80)return false;
        const Frequency low=grid_.low();
        const uint64_t span=uint64_t(grid_.high()-low);
        // A whole monotonic run of bins maps to one column. Compute its
        // boundary once, then find the first maximum using only byte loads.
        // Preserve the exact half-open mapping, ties and pending column.
        if(t.first<t.end){
            // Affine mapping: one base and stride for this accepted tile.
            // For all included bins, both the original and this expression
            // are bounded by span*width (checked at configure).
            const uint64_t origin=uint64_t(grid_.bin(t,t.first)-low)*width_;
            const uint64_t stride=uint64_t(grid_.step())*width_;
            const auto scaled=[&](unsigned k){return origin+uint64_t(k-t.first)*stride;};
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
        ++next_;
        if(next_==grid_.count()){
            commit_until(width_);collecting_=false;complete_=true;
        }
        return true;
    }
    // STOP at a safe transaction boundary: retain displayed data; never
    // advertise an incomplete pass as a complete measurement.
    void freeze(){
        if(collecting_){pending_=Column{};collecting_=false;complete_=false;}
    }
    bool collecting() const{return collecting_;}
    bool complete() const{return complete_;}
    uint32_t generation() const{return generation_;}
    size_t width() const{return width_;}
    const Column* columns() const{return columns_;}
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
private:
    void commit_until(size_t target){
        while(cursor_<target){
            pending_.generation=generation_;columns_[cursor_]=pending_;
            ++cursor_;pending_=Column{};
        }
    }
    Grid grid_{};
    Column* columns_{};
    size_t width_{},cursor_{};
    uint64_t next_{};
    uint32_t generation_{};
    Column pending_{};
    bool collecting_{},complete_{};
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
