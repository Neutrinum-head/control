// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "khz_geometry.hpp"
namespace neptun_khz {
// Exact bin identity belongs to the acquisition grid, never to the viewport.
// Normalized coordinate avoids global 64-bit Q11. Fraction is local Q11 kHz.
struct Position {int32_t whole; uint16_t fraction;};
inline bool operator<(Position a,Position b){return a.whole<b.whole||(a.whole==b.whole&&a.fraction<b.fraction);}
inline Position position(const Grid& g,uint32_t key){
    const int32_t c=g.center2(key>>11u);
    const int32_t local=(int32_t(key&2047u)-int32_t(g.fft/2u))*int32_t(g.step)+(c&1)*1024;
    const int32_t whole=local>=0?local/2048:-int32_t((uint32_t(-local)+2047u)>>11u);
    return {c/2+whole,uint16_t(local-whole*2048)};
}
inline bool valid_key(const Grid& g,uint32_t key){Tile t{};const unsigned k=key&2047u;return g.tile(key>>11u,t)&&k>=t.first&&k<t.end;}
inline bool in_view(Position p,uint32_t lo,uint32_t hi){return p.whole>=int32_t(lo)&&p.whole<int32_t(hi);}
inline bool valid_view(uint32_t lo,uint32_t hi){return hi>lo&&hi<=max_khz;}
inline unsigned column_for_key(const Grid& g,uint32_t key,uint32_t lo,uint32_t hi){
    if(!valid_view(lo,hi)||!valid_key(g,key))return 255;
    const int32_t scaled=g.scaled(g.center2(key>>11u),key&2047u,lo);
    if(scaled<0||uint32_t(scaled)>=(hi-lo)*columns)return 255;
    return uint32_t(scaled)/(hi-lo);
}
inline unsigned marker_column(uint32_t lo,uint32_t hi,uint32_t requested){
    if(!valid_view(lo,hi)||requested<lo||requested>=hi)return 255;
    return (requested-lo)*columns/(hi-lo);
}
// Only local differences are multiplied by 2048. A distant candidate is
// rejected before scaling. Equivalent to the old half-bin sparse criterion.
inline bool near_marker(const Grid& g,uint32_t key,uint32_t khz,uint32_t& distance){
    const Position p=position(g,key);const int32_t d=p.whole-int32_t(khz);
    if(d>10001||d< -10001)return false;
    const int32_t q=d*2048+int32_t(p.fraction);
    distance=uint32_t(q<0?-q:q);return distance<=g.step/2u;
}
inline bool marker_sample(const Grid& g,const Column* data,uint32_t lo,uint32_t hi,uint32_t requested,Peak& out){
    if(!data)return false;
    const unsigned x=marker_column(lo,hi,requested);if(x>=columns)return false;
    if(data[x].valid&&data[x].generation&&valid_key(g,data[x].key)){out={data[x],x};return true;}
    uint32_t best=UINT32_MAX;bool found=false;
    for(unsigned i=0;i<columns;++i){const auto& c=data[i];uint32_t d;
        if(!c.valid||!c.generation||!valid_key(g,c.key)||!near_marker(g,c.key,requested,d))continue;
        if(!found||d<best||(d==best&&c.key<out.sample.key)){out={c,i};best=d;found=true;}
    }return found;
}
inline int32_t label_khz(const Grid& g,uint32_t key){return g.label_khz(g.center2(key>>11u),key&2047u);}
inline int32_t delta_khz(const Grid& g,uint32_t a,uint32_t b){
    const auto x=position(g,a),y=position(g,b);int32_t whole=y.whole-x.whole;
    const int32_t sub=int32_t(y.fraction)-int32_t(x.fraction);
    // Nearest kHz with ties away from zero, for signed displayed delta.
    if(sub>1024||(sub==1024&&whole>=0))++whole;
    else if(sub< -1024||(sub== -1024&&whole<=0))--whole;
    return whole;
}
// Original coordinates, not rounded labels, determine continuity. Accepted
// tiles have integral stride and contiguous bin lattice across boundaries.
inline bool adjacent(const Grid& g,uint32_t a,uint32_t b){
    if(b<=a||!valid_key(g,a)||!valid_key(g,b))return false;
    const unsigned ai=a>>11u,bi=b>>11u;
    if(ai==bi)return b-a==1u;
    if(bi!=ai+1u)return false;
    Tile x{},y{};return g.tile(ai,x)&&g.tile(bi,y)&&(a&2047u)+1u==x.end&&(b&2047u)==y.first;
}
inline bool connect_columns(const Grid& g,const Column& a,unsigned ax,const Column& b,unsigned bx,bool dense,bool qualified){
    if(!qualified||!a.valid||!b.valid||!a.generation||a.generation!=b.generation||bx<=ax||b.key<=a.key||!valid_key(g,a.key)||!valid_key(g,b.key))return false;
    return (dense&&bx-ax==1u)||adjacent(g,a.key,b.key);
}
// Compact archive view, same key/level arrays used by existing CSV IPC pages.
struct SavedTrace {
    Grid grid{};uint32_t view_lo{},view_hi{};uint32_t key[columns]{};uint8_t level[columns]{};bool valid{};
    void clear_levels(){for(auto& v:level)v=255;}
    bool set_view(uint32_t lo,uint32_t hi){if(!valid_view(lo,hi))return false;view_lo=lo;view_hi=hi;clear_levels();return true;}
    bool configure(const Grid& g,uint32_t lo,uint32_t hi){valid=false;if(!g.count||g.count>(1u<<21)||!set_view(lo,hi))return false;grid=g;return true;}
    bool add(uint32_t k,uint8_t v){
        if(v>80||!valid_key(grid,k)||!valid_view(view_lo,view_hi))return false;
        add_validated(k,grid.center2(k>>11u),v);return true;
    }
    bool project_range(unsigned i,unsigned first,const uint8_t* v,unsigned n){
        Tile t{};if(!v||!grid.tile(i,t)||first<t.first||first>t.end||n>t.end-first)return false;
        for(unsigned k=0;k<n;++k)if(v[k]>80)return false;
        return project_validated(i,t,first,v,n);
    }
    bool project_tile(unsigned i,const uint8_t* v,unsigned n){Tile t{};if(!v||n!=grid.fft||!grid.tile(i,t))return false;
        for(unsigned k=0;k<n;++k)if(v[k]>80)return false;
        return project_validated(i,t,t.first,v+t.first,t.end-t.first);
    }
private:
    friend struct ArchiveRows;
    friend class CsvDecoder;
    // Only after key, amplitude, view and tile have been validated by caller.
    void add_validated(uint32_t k,int32_t center,uint8_t v){
        const int32_t s=grid.scaled(center,k&2047u,view_lo);
        const uint32_t span=view_hi-view_lo;
        if(s<0||uint32_t(s)>=span*columns)return;
        const unsigned x=uint32_t(s)/span;
        if(level[x]==255||v>level[x]){key[x]=k;level[x]=v;}
    }
    bool project_validated(unsigned i,const Tile& t,unsigned first,const uint8_t* v,unsigned n){
        const auto lo=view_lo,hi=view_hi;const uint32_t span=hi-lo;
        if(!valid_view(lo,hi))return false;
        const unsigned a=grid.lower2(t.center2,int32_t(lo*2u)),b=grid.lower2(t.center2,int32_t(hi*2u));
        const unsigned start=a>first?a:first,end=b<first+n?b:first+n;
        for(unsigned k=start;k<end;++k){const auto x=unsigned(grid.scaled(t.center2,k,lo))/span;
            if(x>=columns)return false; // cannot occur for validated grid and clip
            const uint8_t value=v[k-first];if(level[x]==255||value>level[x]){level[x]=value;key[x]=Grid::key(i,k);}
        }return true;
    }
};
// Exact logical row mapping: first and last tile may be cropped, middle
// tiles have constant integral stride. No full sweep array or absolute Hz.
struct ArchiveRows {
    uint32_t first_count{},stride{},total{},first_bin{};
    bool setup(const Grid& g){total=0;Tile a{},z{};
        if(!g.count||g.count>710u||!g.tile(0,a)||!g.tile(g.count-1u,z))return false;
        first_bin=a.first;first_count=a.end-a.first;stride=0;total=first_count;
        if(g.count>1){
            if(g.width!=10000u||(g.step!=160000u/(g.fft>>8u)&&g.step!=80000u/(g.fft>>8u)))return false;
            stride=g.end-g.first;
            if(!stride||!first_count||a.end!=g.end||z.first!=g.first||z.end<=z.first)return false;
            total+=(g.count-2u)*stride+z.end-z.first;
        }return total!=0;
    }
    bool locate(const Grid& g,uint32_t row,uint32_t& key)const{
        if(row>=total)return false;
        if(row<first_count){key=Grid::key(0,first_bin+row);return true;}
        if(!stride)return false;
        const unsigned p=row-first_count;
        key=Grid::key(1u+p/stride,g.first+p%stride);return true;
    }
    uint32_t lower(const Grid& g,uint32_t khz)const{
        uint32_t a=0,b=total;while(a<b){const unsigned m=a+(b-a)/2;uint32_t k=0;
            if(!locate(g,m,k))return total;
            if(position(g,k).whole<int32_t(khz))a=m+1;else b=m;
        }return a;
    }
    bool project(SavedTrace& dst,uint32_t offset,const uint8_t* data,unsigned n)const{
        if(!data||offset>total||n>total-offset)return false;
        for(unsigned i=0;i<n;++i)if(data[i]>80)return false;
        while(n){uint32_t key=0;Tile t{};if(!locate(dst.grid,offset,key)||!dst.grid.tile(key>>11u,t))return false;
            const unsigned k=key&2047u,available=t.end-k,run=n<available?n:available;
            if(!run||!dst.project_validated(key>>11u,t,k,data,run))return false;
            offset+=run;data+=run;n-=run;
        }return true;
    }
};
}
