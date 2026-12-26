// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
namespace neptun_khz {
// Native geometry, kHz with exact local fractional bin spacing.
// Inputs: integral kHz endpoints and rates, FFT256..2048,
// rate <=20 MHz. Global RF center in half-kHz units.
constexpr uint32_t max_khz=7100000u;
constexpr unsigned columns=205u;
constexpr uint32_t unit=2048u; // local 1/2048 kHz, NOT 1/2048 Hz
struct Tile { int32_t center2; unsigned first,end; };
struct Grid {
    uint32_t lo{},hi{},width{},step{},count{};
    int32_t edge2{};
    unsigned fft{},first{},end{};
    bool configure(uint32_t a,uint32_t b,uint32_t rate_hz,unsigned n,uint32_t usable_hz){
        count=0;
        if(b<=a||b>max_khz||!rate_hz||rate_hz>20000000u||!usable_hz||usable_hz>rate_hz||rate_hz%1000u||usable_hz%1000u||n<256u||n>2048u||(n&(n-1u)))return false;
        const uint32_t w=usable_hz/1000u,fs=rate_hz/1000u;
        const uint32_t prod=w*n,used=prod/fs;
        if(prod-used*fs)return false;
        const uint32_t whole=(b-a-1u)/w;
        lo=a;hi=b;width=w;fft=n;step=(fs<<3u)/(n>>8u);
        edge2=int32_t(a*2u)-int32_t(w-1u-(b-a-1u-whole*w));
        count=whole+1u;first=(n-used+1u)/2u;end=first+used;
        return true;
    }
    int32_t center2(unsigned i)const{return edge2+int32_t(i*width*2u+width);}
    // ceil((edge-center)/step) + N/2, saturated to FFT.
    unsigned lower2(int32_t c,int32_t e)const{
        const int32_t d=e-c;
        if(d<=-20000)return 0;
        if(d>=20000)return fft;
        const uint32_t mag=uint32_t(d<0?-d:d)*1024u;
        const unsigned half=fft/2u;
        if(d<0){const unsigned q=mag/step;return q>half?0:half-q;}
        const unsigned q=(mag+step-1u)/step;return q>half?fft:half+q;
    }
    bool tile(uint32_t i,Tile& t)const{
        if(i>=count)return false;
        const int32_t c=center2(i),a=c-int32_t(width),b=c+int32_t(width);
        const int32_t l=a<int32_t(lo*2u)?int32_t(lo*2u):a,h=b>int32_t(hi*2u)?int32_t(hi*2u):b;
        t={c,l==a?first:lower2(c,l),h==b?end:lower2(c,h)};
        return l<h&&t.first<=t.end;
    }
    // Exact floor((f_bin - view_lo)*205) in kHz-scaled units.
    // 10 MHz*2048*205 + 1024*205 + 2047 < UINT32_MAX.
    // Global integer-kHz part*205 fits int32_t. No global Q11, no callback.
    int32_t scaled(int32_t c,unsigned k,uint32_t view_lo)const{
        const int32_t local=(int32_t(k)-int32_t(fft/2u))*int32_t(step)+(c&1)*1024;
        const uint32_t mag=uint32_t(local<0?-local:local)*columns;
        const int32_t fraction=local<0?-int32_t((mag+2047u)>>11u):int32_t(mag>>11u);
        return (c/2-int32_t(view_lo))*int32_t(columns)+fraction;
    }
    // Bin identity is independent of rounded frequency labels.
    static uint32_t key(uint32_t tile_index,unsigned bin){return (tile_index<<11u)|bin;}
    // At user-visible boundary only. For nonnegative RF, nearest integer kHz.
    int32_t label_khz(int32_t c,unsigned k)const{
        const int32_t local=(int32_t(k)-int32_t(fft/2u))*int32_t(step)+(c&1)*1024+1024;
        const int32_t q=local<0?-int32_t((uint32_t(-local)+2047u)>>11u):int32_t(uint32_t(local)>>11u);
        return c/2+q;
    }
};
}

namespace neptun_khz {
struct Column {uint32_t key{},generation{};uint8_t level{};bool valid{};};
static_assert(sizeof(Column)==12,"compact column");
struct Peak {Column sample{};unsigned column{};};
class Trace {
public:
 bool configure(const Grid& g,Column* data){collecting_=complete_=false;columns_=nullptr;generation_=0;if(!g.count||g.count>(1u<<21)||!data)return false;grid_=g;columns_=data;for(unsigned i=0;i<columns;++i)data[i]=Column{};return true;}
 bool begin_pass(){if(!columns_||collecting_)return false;if(generation_==UINT32_MAX){for(unsigned i=0;i<columns;++i)columns_[i]=Column{};generation_=0;}++generation_;next_=cursor_=0;pending_=Column{};collecting_=true;complete_=false;return true;}
 bool accept(uint32_t index,const uint8_t* v,unsigned n){
  Tile t{};if(!collecting_||index!=next_||!grid_.tile(index,t)||!v||n!=grid_.fft)return false;
  for(unsigned k=0;k<n;++k)if(v[k]>80)return false;
  const uint32_t span=grid_.hi-grid_.lo;
  if(t.first<t.end){const uint32_t last=uint32_t(grid_.scaled(t.center2,t.end-1u,grid_.lo));
   for(unsigned k=t.first;k<t.end;){const uint32_t first=uint32_t(grid_.scaled(t.center2,k,grid_.lo));unsigned target=cursor_;
    while(target+1u<columns&&first>=span*(target+1u))++target;
    commit_until(target);unsigned end=t.end;
    if(target+1u<columns){const uint32_t boundary=span*(target+1u);if(last>=boundary){unsigned lo=k+1u,hi=end;while(lo<hi){const unsigned mid=lo+(hi-lo)/2u;if(uint32_t(grid_.scaled(t.center2,mid,grid_.lo))<boundary)lo=mid+1u;else hi=mid;}end=lo;}}
    unsigned peak=k;for(unsigned j=k+1u;j<end;++j)if(v[j]>v[peak])peak=j;
    if(!pending_.valid||v[peak]>pending_.level){pending_.key=Grid::key(index,peak);pending_.level=v[peak];pending_.valid=true;}k=end;
   }
  }
  if(++next_==grid_.count){commit_until(columns);collecting_=false;complete_=true;}return true;
 }
 void freeze(){if(collecting_){pending_=Column{};collecting_=false;complete_=false;}}
 bool collecting()const{return collecting_;}bool complete()const{return complete_;}uint32_t generation()const{return generation_;}
 const Grid& geometry()const{return grid_;}
 bool peak(Peak& p)const{if(!columns_)return false;bool found=false;for(unsigned i=0;i<columns;++i){const auto& c=columns_[i];if(c.valid&&(!found||c.level>p.sample.level)){p.sample=c;p.column=i;found=true;}}return found;}
private:
 void commit_until(unsigned target){while(cursor_<target){pending_.generation=generation_;columns_[cursor_++]=pending_;pending_=Column{};}}
 Grid grid_{};Column* columns_{};uint32_t next_{},generation_{};unsigned cursor_{};Column pending_{};bool collecting_{},complete_{};
};
}
