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
#if defined(__arm__) || defined(NEPTUN_F177_NATIVE32)
#define NEPTUN_F177_NATIVE_GEOMETRY_ACTIVE 1
// The production PRALINE path has integral kHz endpoints/rates/widths,
// FFT256..2048 and Fs <=20 MHz. Keep the general 64-bit oracle on host.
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
        if(numerator-used*fs)return false;
        const uint32_t span=hi-lo,whole=(span-1u)/w;
        lo_=lo;hi_=hi;width_=w;fft_=fft;step_=(rate<<3u)/(fft>>8u);
        edge_=int32_t(lo*2u)-int32_t(w-1u-(span-1u-whole*w));
        first_=(fft-used+1u)/2u;end_=first_+used;count_=whole+1u;return true;
    }
#if !defined(__arm__)
    // Native-path HOST adapter for the existing integral-kHz CSV fixtures.
    // The default HOST build retains the unrestricted 64-bit reference API.
    bool configure(int64_t lo,int64_t hi,int64_t domain_hi,uint32_t rate,unsigned fft,uint32_t usable){
        count_=0;
        if(lo<0||hi<=lo||hi>domain_hi||hi>7100000000LL||lo%1000||hi%1000)return false;
        return configure_praline(uint32_t(lo/1000),uint32_t(hi/1000),rate,fft,usable);
    }
#endif
    // Same public coordinate units; no generic geometry is called by PRALINE.
    uint64_t count() const{return count_;}
    unsigned fft() const{return fft_;}
    Frequency low() const{return Frequency(lo_*125u)<<14u;}
    Frequency high() const{return Frequency(hi_*125u)<<14u;}
    Frequency step() const{return step_;}
    uint32_t low_khz() const{return lo_;}
    uint32_t high_khz() const{return hi_;}
    uint32_t step_q11() const{return step_;}
    int32_t center2(unsigned i) const{return edge_+int32_t(i*width_*2u+width_);}
    // Valid bins have |k-N/2|*step/8 <= 2,560,000,000 (Q8).
    __attribute__((noinline,noclone)) Frequency bin(const Tile& t,unsigned k) const{
        const int32_t d=int32_t(k)-int32_t(fft_/2u);
        const uint32_t m=uint32_t(d<0?-d:d)*(step_>>3u);
        const Frequency local=Frequency(m)<<3u;
        return t.center_hz*units+(d<0?-local:local);
    }
    __attribute__((noipa)) unsigned lower2(int32_t center,int32_t edge) const{
        const int32_t d=edge-center;
        if(d<=-20000)return 0;
        if(d>=20000)return fft_;
        const uint32_t mag=uint32_t(d<0?-d:d)*128000u,st=step_>>3u;
        const unsigned half=fft_/2u;
        if(d<0){const unsigned q=mag/st;return q>half?0:half-q;}
        const unsigned q=(mag+st-1u)/st;return q>half?fft_:half+q;
    }
    __attribute__((noipa)) bool tile(uint64_t i,Tile& t) const{
        if(i>=count_)return false;
        const int32_t c=center2(unsigned(i)),a=c-int32_t(width_),b=c+int32_t(width_);
        const int32_t lo=int32_t(lo_*2u),hi=int32_t(hi_*2u);
        const int32_t l=a<lo?lo:a,h=b>hi?hi:b;
        t.low_hz=int64_t(l*125)*4;t.high_hz=int64_t(h*125)*4;t.center_hz=int64_t(c*125)*4;
        t.first=l==a?first_:lower2(c,l);t.end=h==b?end_:lower2(c,h);
        return l<h&&t.first<=t.end;
    }
    // CSV keys already encode the original tile and FFT bin, never a pixel.
    __attribute__((noipa)) Frequency key_frequency(uint32_t key) const{
        const unsigned i=key>>11u,k=key&2047u;
        if(i>=count_||k>=fft_)return 0;
        Tile t{};t.center_hz=int64_t(center2(i)*125)*4;
        return bin(t,k);
    }
private:
    uint32_t lo_{},hi_{},width_{},step_{},count_{};
    int32_t edge_{};
    unsigned fft_{},first_{},end_{};
};
// Exact phase accumulator; full scaled kHz domain fits uint32_t.
constexpr uint32_t phase_width=205u;
struct Phase {uint32_t q,r;};
using RunConsumer=void(*)(void*,unsigned,unsigned,uint8_t);
// Input bins are validated before entry. Crop bounds are the same half-open
// integral-kHz viewport as LIVE and the existing CSV/HOLD paths.
// The wide-sweep single-column path retains a byte-only max reduction.
__attribute__((noipa)) inline void project_clipped_runs(const Grid& g,uint32_t lo,uint32_t hi,
    int32_t center,unsigned first,unsigned start,unsigned end,const uint8_t* bins,void* context,RunConsumer emit){
    if(start>=end)return;
    // Q8 is exact for every accepted integral-kHz rate (step_q11 % 8 == 0).
    // Use unsigned local magnitude: 10 MHz * 256 exceeds INT32_MAX.
    constexpr uint32_t unit=256000u;
    const uint32_t st=g.step_q11()>>3u;
    const int32_t d=int32_t(start)-int32_t(g.fft()/2u);
    const uint32_t mag=uint32_t(d<0?-d:d)*st,whole=mag/unit;
    const int32_t fraction=int32_t(mag-whole*unit);
    int32_t khz=center/2-int32_t(lo)+(d<0?-int32_t(whole):int32_t(whole));
    int32_t sub=(center&1)*128000+(d<0?-fraction:fraction);
    if(sub<0){--khz;sub+=unit;}else if(sub>=int32_t(unit)){++khz;sub-=unit;}
    const uint32_t product=uint32_t(sub)*phase_width,scaled_step=st*phase_width;
    const uint32_t q=product/unit,dq=scaled_step/unit;
    Phase p{uint32_t(khz)*phase_width+q,product-q*unit};
    const Phase inc{dq,scaled_step-dq*unit};
    const uint32_t extent=hi-lo;
    unsigned col=p.q/extent,peak=start;
    uint32_t edge=(col+1u)*extent;
    const uint32_t last=end-start-1u,base=p.q+inc.q*last;
    // inc.r*last+p.r <= 2048*(unit-1) < UINT32_MAX.
    if(base<edge){
        const uint32_t gap=edge-base;
        if(gap>last||p.r+inc.r*last<gap*unit){
            for(unsigned k=start+1;k<end;++k)if(bins[k-first]>bins[peak-first])peak=k;
            emit(context,col,peak-first,bins[peak-first]);return;
        }
    }
    for(unsigned k=start+1;k<end;++k){
        p.q+=inc.q;p.r+=inc.r;if(p.r>=unit){p.r-=unit;++p.q;}
        if(p.q>=edge){
            emit(context,col,peak-first,bins[peak-first]);
            do{++col;edge+=extent;}while(p.q>=edge);
            peak=k;
        }else if(bins[k-first]>bins[peak-first])peak=k;
    }
    emit(context,col,peak-first,bins[peak-first]);
}
// Adapter for archive subranges: validate and clip once before reduction.
__attribute__((noipa)) inline void project_runs(const Grid& g,uint32_t lo,uint32_t hi,
    unsigned index,unsigned first,const uint8_t* bins,unsigned n,void* context,RunConsumer emit){
    if(!bins||!n||hi<=lo||hi>7100000u||index>=g.count()||first>g.fft()||n>g.fft()-first)return;
    const int32_t center=g.center2(index);
    const unsigned a=g.lower2(center,int32_t(lo*2u)),b=g.lower2(center,int32_t(hi*2u));
    const unsigned start=first>a?first:a,end=first+n<b?first+n:b;
    project_clipped_runs(g,lo,hi,center,first,start,end,bins,context,emit);
}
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
#if defined(NEPTUN_F177_NATIVE_GEOMETRY_ACTIVE)
        // The pinned target uses the 205-column viewport; its validated
        // 7.1 GHz extent proves the original overflow guard by construction.
        if(!grid.count()||!columns||width!=phase_width)return false;
#else
        if(!grid.count()||!columns||!width||
           uint64_t(width)>UINT64_MAX/uint64_t(grid.high()-grid.low()))return false;
#endif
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
#if defined(NEPTUN_F177_NATIVE_GEOMETRY_ACTIVE)
        if(t.first<t.end){
            RunContext ctx{this,&t,t.first};
            project_clipped_runs(grid_,grid_.low_khz(),grid_.high_khz(),grid_.center2(unsigned(index)),
                                 t.first,t.first,t.end,values+t.first,&ctx,accept_run);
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
#if defined(NEPTUN_F177_NATIVE_GEOMETRY_ACTIVE)
    struct RunContext {Trace* trace;const Tile* tile;unsigned first;};
    static void accept_run(void* opaque,unsigned target,unsigned peak,uint8_t level){
        auto& c=*static_cast<RunContext*>(opaque);auto& self=*c.trace;
        self.commit_until(target);
        if(!self.pending_.valid||level>self.pending_.level){
            self.pending_.frequency=self.grid_.bin(*c.tile,c.first+peak);
            self.pending_.level=level;self.pending_.valid=true;
        }
    }
#endif
    __attribute__((noinline,noclone)) void commit_until(size_t target){
        while(cursor_<target){
            pending_.generation=generation_;columns_[cursor_]=pending_;
            ++cursor_;pending_=Column{};
        }
    }
    Grid grid_{};
    Column* columns_{};
    size_t width_{},cursor_{};
#if defined(NEPTUN_F177_NATIVE_GEOMETRY_ACTIVE)
    uint32_t next_{};
#else
    uint64_t next_{};
#endif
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
