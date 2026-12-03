// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include "measurement_core.hpp"
#include "channel_config.hpp"

namespace neptun_range {
constexpr uint32_t fs=20000000u, quantum=fs/16u;
constexpr unsigned max_tiles=16, display_points=128;
constexpr int64_t max_hz=7100000000LL;
using Request=neptun_measure_core::Range;
using Channel=neptun_config::Channel;

struct Plan {
    int64_t low{},high{},first_center{};
    uint32_t width{};
    unsigned tiles{};
    Channel cfg{};
};
inline unsigned fft_size(const Plan& p){return neptun_config::fft_size(p.cfg);}
inline unsigned stride(const Plan& p){return (p.width/quantum)*(fft_size(p)/16u);}
inline bool valid(const Plan& p){
    if(!neptun_config::valid(p.cfg)||p.low<0||p.high>max_hz||p.high<=p.low||
       p.high-p.low<=fs||!p.width||p.width>fs||p.width%quantum||
       !p.tiles||p.tiles>max_tiles)return false;
    const int64_t span=p.high-p.low,total=int64_t(p.tiles)*p.width;
    if(total<span||total-p.width>=span)return false;
    const int64_t expected=p.low+(span-(total-p.width))/2;
    return p.first_center==expected&&expected>=p.low&&
           expected+int64_t(p.tiles-1)*p.width<p.high;
}
inline bool make_plan(const Request& r,const Channel& cfg,Plan& out){
    out=Plan{};
    if(!neptun_measure_core::valid(r)||!neptun_config::valid(cfg)||
       r.high-r.low<=fs)return false;
    const uint32_t width=r.usable_hz/quantum*quantum;
    if(!width)return false;
    if(r.high-r.low>int64_t(max_tiles)*width)return false;
    const uint32_t span32=uint32_t(r.high-r.low);
    const unsigned count=(span32+width-1u)/width;
    if(!count||count>max_tiles)return false;
    const int64_t span=r.high-r.low,total=int64_t(count)*width;
    out.low=r.low;out.high=r.high;out.width=width;out.tiles=unsigned(count);
    out.first_center=r.low+(span-(total-width))/2;out.cfg=cfg;
    return valid(out);
}
struct Tile {int64_t low{},high{},center{};};
inline bool tile(const Plan& p,unsigned i,Tile& out){
    if(!valid(p)||i>=p.tiles)return false;
    out.center=p.first_center+int64_t(i)*p.width;
    const int64_t lo=out.center-p.width/2,hi=out.center+p.width/2;
    out.low=lo<p.low?p.low:lo;out.high=hi>p.high?p.high:hi;
    return out.low<out.high;
}
// Exact rational FFT grid in millihertz; no floating rounding at a seam.
inline int64_t bin_millihz(const Plan& p,const Tile& t,unsigned k){
    const uint32_t step=78125000u>>p.cfg.fft_shift;
    return t.center*1000+(int64_t(k)-int64_t(fft_size(p)/2u))*step;
}
// Existing target integer-Hz marker convention, not a measured LO.
inline int64_t nominal_hz(const Plan& p,const Tile& t,unsigned k){
    return t.center+neptun_config::bin_offset(p.cfg,k);
}
inline unsigned lower_bin(const Plan& p,const Tile& t,int64_t hz){
    unsigned lo=0,hi=fft_size(p);
    while(lo<hi){
        const unsigned mid=lo+(hi-lo)/2;
        if(bin_millihz(p,t,mid)<hz*1000)lo=mid+1;else hi=mid;
    }
    return lo;
}
struct Selection {unsigned first{},end{};};
inline bool select(const Plan& p,const Tile& t,Selection& s){
    if(!valid(p)||t.low>=t.high||t.low<p.low||t.high>p.high)return false;
    s.first=lower_bin(p,t,t.low);s.end=lower_bin(p,t,t.high);
    return s.first<s.end&&s.end<=fft_size(p);
}
// Exact caller storage requirement, excluding bins outside accepted intervals.
inline size_t required_bins(const Plan& p){
    if(!valid(p))return 0;
    unsigned expected=0;size_t total=0;
    for(unsigned i=0;i<p.tiles;++i){
        Tile t{};Selection s{};
        if(!tile(p,i,t)||!select(p,t,s))return 0;
        const unsigned first=i*stride(p)+s.first;
        if(i&&first!=expected)return 0;
        expected=i*stride(p)+s.end;total+=s.end-s.first;
    }
    return total;
}
inline bool same_acquisition(const Channel& a,const Channel& b){
    return neptun_config::valid(a)&&neptun_config::valid(b)&&
           a.fft_shift==b.fft_shift&&a.hann==b.hann&&a.average==b.average&&
           a.lna==b.lna&&a.vga==b.vga&&a.amp==b.amp;
}
struct Evidence {
    unsigned index{};
    int64_t programmed_center{},qualified_low{},qualified_high{};
    uint32_t rate{},first_seq{},last_seq{},tick{};
    Channel cfg{};
    bool model_ok{},tune_ok{},complete{},coverage_qualified{};
};
struct Record {
    Tile tile{};
    uint32_t first_seq{},last_seq{},tick{};
    unsigned first_bin{},count{};
    size_t offset{};
};
enum class State:uint8_t {Idle,Collecting,Ready,Failed};

// Caller owns the output buffer; no allocation, IO, tuning, or SD access.
// A capture must be completed/checked at the IPC boundary before accept().
// Only Ready exposes a snapshot; any rejected tile invalidates the sweep.
class Snapshot {
public:
    bool begin(const Plan& p,uint8_t* output,size_t capacity,bool require_qualified=true){
        abort();
        const size_t n=required_bins(p);
        if(!n||!output||capacity<n)return false;
        p_=p;output_=output;capacity_=capacity;required_=n;
        require_qualified_=require_qualified;last_seq_=0;
        reset_sweep();return true;
    }
    bool restart(){
        if(!ready()||last_seq_==UINT32_MAX)return false;
        reset_sweep();return true;
    }
    bool accept(const Evidence& e,const uint8_t* values,size_t count){
        if(state_!=State::Collecting)return false;
        Tile t{};Selection s{};
        if(e.index!=next_||!tile(p_,next_,t)||!select(p_,t,s)||
           !e.complete||!e.model_ok||(require_qualified_&&(!e.tune_ok||!e.coverage_qualified))||
           e.programmed_center!=t.center||e.rate!=fs||
           !same_acquisition(p_.cfg,e.cfg)||
           e.qualified_low<t.center-int64_t(fs/2u)||
           e.qualified_high>t.center+int64_t(fs/2u)||
           !neptun_measure_core::covers({t.low,t.high,t.center},e.qualified_low,e.qualified_high)||
           !values||count!=fft_size(p_)||!e.first_seq||e.last_seq<e.first_seq||
           e.last_seq-e.first_seq!=fft_size(p_)/128u-1u||
           (last_seq_&&(last_seq_==UINT32_MAX||e.first_seq!=last_seq_+1u)))return reject();
        const size_t take=s.end-s.first;
        if(used_>required_||take>required_-used_||used_>capacity_||take>capacity_-used_)return reject();
        for(size_t k=0;k<count;++k)if(values[k]>80u)return reject();
        if(next_){
            const auto& last=records_[next_-1];
            if(next_*stride(p_)+s.first!=(next_-1u)*stride(p_)+last.first_bin+last.count)
                return reject();
        }
        // Reduce for display without replacing or interpolating full-bin values.
        // The ordered grid lets one monotonic display cursor avoid 64-bit division.
        const int64_t span=(p_.high-p_.low)*1000;
        for(unsigned k=s.first;k<s.end;++k){
            const int64_t hz=bin_millihz(p_,t,k),rel=hz-p_.low*1000;
            while(pixel_+1u<display_points&&rel*display_points>=span*(pixel_+1u))++pixel_;
            const uint8_t level=values[k];
            if(!present_[pixel_]||level>display_[pixel_])display_[pixel_]=level;
            present_[pixel_]=1;
            if(level>peak_level_){peak_level_=level;peak_millihz_=hz;peak_hz_=nominal_hz(p_,t,k);}
        }
        // memmove permits an overlapping caller buffer; reduction already read input.
        std::memmove(output_+used_,values+s.first,take);
        auto& r=records_[next_];r.tile=t;r.first_seq=e.first_seq;r.last_seq=e.last_seq;r.tick=e.tick;
        r.first_bin=s.first;r.count=unsigned(take);r.offset=used_;
        qualified_=qualified_&&e.coverage_qualified&&e.tune_ok;
        used_+=take;last_seq_=e.last_seq;++next_;
        if(next_==p_.tiles){
            if(used_!=required_)return reject();
            state_=State::Ready;
        }
        return true;
    }
    void abort(){state_=State::Failed;output_=nullptr;capacity_=0;required_=0;used_=0;next_=0;}
    State state() const{return state_;}
    bool ready() const{return state_==State::Ready;}
    bool coverage_qualified() const{return ready()&&qualified_;}
    unsigned accepted_tiles() const{return next_;}
    const Plan* plan() const{return ready()?&p_:nullptr;}
    const Record* record(unsigned i) const{return ready()&&i<p_.tiles?&records_[i]:nullptr;}
    const uint8_t* bins() const{return ready()?output_:nullptr;}
    size_t bin_count() const{return ready()?used_:0;}
    // UI-only projection. Unknown pixels retain the caller's prior value.
    // Never grants access to incomplete full-bin/CSV snapshot data.
    bool preview_into(uint8_t (&bars)[display_points],int64_t& hz,uint8_t& level) const{
        if(!next_||(state_!=State::Collecting&&!ready()))return false;
        for(unsigned k=0;k<display_points;++k)if(present_[k])bars[k]=display_[k];
        level=peak_level_;hz=level?peak_hz_:0;
        return true;
    }
    const uint8_t* display() const{return ready()?display_:nullptr;}
    const uint8_t* display_present() const{return ready()?present_:nullptr;}
    uint8_t peak_level() const{return ready()?peak_level_:0;}
    int64_t peak_hz() const{return ready()&&peak_level_?peak_hz_:0;}
    int64_t peak_millihz() const{return ready()&&peak_level_?peak_millihz_:0;}
private:
    void reset_sweep(){
        qualified_=true;
        for(unsigned i=0;i<display_points;++i){display_[i]=0;present_[i]=0;}
        peak_level_=0;peak_millihz_=0;peak_hz_=0;next_=0;used_=0;pixel_=0;
        state_=State::Collecting;
    }
    bool reject(){abort();return false;}
    Plan p_{};
    Record records_[max_tiles]{};
    uint8_t display_[display_points]{},present_[display_points]{};
    uint8_t* output_{nullptr};
    size_t capacity_{0},required_{0},used_{0};
    uint32_t last_seq_{0};
    unsigned next_{0},pixel_{0};
    uint8_t peak_level_{0};
    int64_t peak_millihz_{0},peak_hz_{0};
    bool require_qualified_{true},qualified_{false};
    State state_{State::Idle};
};
}
