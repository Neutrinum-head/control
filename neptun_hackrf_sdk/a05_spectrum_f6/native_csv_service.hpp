// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "native_csv.hpp"
// csv_wire.hpp must precede this header, unchanged from the qualified lane.
namespace neptun_khz {
struct RpcTrace : SavedTrace {
    Channel config{};
    uint32_t rate{};
    void reset(){valid=false;rate=0;view_lo=view_hi=0;config=Channel{};clear_levels();}
    bool view_matches(const Channel& c)const{return view_lo==c.start_khz&&view_hi==c.stop_khz;}
    bool same_rf(const Channel& c,uint32_t fs)const{return rate==fs&&neptun_config::same_acquisition(config,c);}
    bool compatible(const Channel& c,uint32_t fs)const{return valid&&rate==fs&&config.start_khz==c.start_khz&&config.stop_khz==c.stop_khz&&neptun_config::same_acquisition(config,c);}
};
constexpr unsigned archive_block_size=128;
struct ArchiveBlock {
    uint32_t digest;
    uint8_t bins[archive_block_size];
    uint32_t hash(uint32_t index)const{
        uint32_t h=2166136261u;
        for(unsigned i=0;i<4;++i){h=(h^uint8_t(index))*16777619u;index>>=8;}
        for(auto v:bins)h=(h^v)*16777619u;
        return h;
    }
};
static_assert(sizeof(ArchiveBlock)==132,"checked binary block extent");
}
namespace neptun_csv_wire {
constexpr unsigned page_columns=(capacity-2)/5;
static_assert(page_columns==28,"bounded page extent");
inline unsigned page_size(unsigned page){
    if(page>=(neptun_khz::columns+page_columns-1u)/page_columns)return 0;
    const unsigned remaining=neptun_khz::columns-page*page_columns;
    return remaining<page_columns?remaining:page_columns;
}
// Keep existing v2 packet and metadata/page layout. The view is explicit
// in all target M0 transactions. No CSV or SD legacy parser in this service.
inline void encode_meta(const neptun_khz::RpcTrace& t,Packet& p,bool explicit_view){
    const auto& c=t.config;p.n=20;p.data[0]=1;
    neptun_spectrum::put32(p.data+1,c.start_khz);
    neptun_spectrum::put32(p.data+5,c.stop_khz);
    neptun_spectrum::put32(p.data+9,t.rate);
    neptun_config::write_controls(p.data+13,c);
    if(explicit_view){p.n=28;neptun_spectrum::put32(p.data+20,t.view_lo);neptun_spectrum::put32(p.data+24,t.view_hi);}
}
inline bool decode_meta(neptun_khz::RpcTrace& t,const Packet& p){
    using namespace neptun_khz;
    if(p.data[0]!=1||p.n!=(t.view_hi?28u:20u))return false;
    if(t.view_hi&&(neptun_spectrum::get32(p.data+20)!=t.view_lo||neptun_spectrum::get32(p.data+24)!=t.view_hi))return false;
    Channel c;c.start_khz=neptun_spectrum::get32(p.data+1);c.stop_khz=neptun_spectrum::get32(p.data+5);
    const auto rate=neptun_spectrum::get32(p.data+9);neptun_config::read_controls(c,p.data+13);
    Grid g;if(!csv_grid(g,c,rate,neptun_config::wide(c)))return false;
    const auto lo=t.view_hi?t.view_lo:g.lo,hi=t.view_hi?t.view_hi:g.hi;
    if(!t.configure(g,lo,hi))return false;
    t.config=c;t.rate=rate;return true;
}
inline bool decode_page(neptun_khz::RpcTrace& t,const Packet& p,unsigned page){
    using namespace neptun_khz;
    const unsigned n=page_size(page);
    if(!n||p.n!=2+5*n||p.data[0]!=1||p.data[1]!=page)return false;
    // Validate all entries before modifying the destination.
    for(unsigned i=0;i<n;++i){const auto* d=p.data+2+5*i;const auto v=d[0];const auto k=neptun_spectrum::get32(d+1);
        if(v!=255&&(v>80||column_for_key(t.grid,k,t.view_lo,t.view_hi)!=page*page_columns+i))return false;
    }
    for(unsigned i=0;i<n;++i){const unsigned x=page*page_columns+i;const auto* d=p.data+2+5*i;
        t.level[x]=d[0];t.key[x]=neptun_spectrum::get32(d+1);
    }return true;
}
#ifndef NEPTUN_CSV_CLIENT
class Service {
public:
    Service(uint8_t* cache=nullptr,unsigned capacity=0):decoder_(trace_),cache_(cache),capacity_(cache?capacity:0){}
    // Called only at the existing qualified RF ownership transition.
    bool release_cache(){const bool used=dirty_;dirty_=false;cached_=0;if(state_!=2)state_=0;return used;}
    bool execute(const Packet& q,Packet& r){
        if(!q.seq||q.seq<=last_||q.n>capacity||q.op<Begin||q.op>Load)return false;
        last_=q.seq;r.seq=q.seq;r.op=q.op;r.n=1;r.data[0]=0;
        switch(q.op){
        case Begin:{
            if(q.n!=0&&q.n!=8)return true;
            const uint32_t lo=q.n?neptun_spectrum::get32(q.data):0,hi=q.n?neptun_spectrum::get32(q.data+4):0;
            state_=0;trace_.reset();written_=cached_=cache_first_=0;
            if(q.n&&!neptun_khz::valid_view(lo,hi))return true;
            explicit_view_=q.n!=0;decoder_.restart(lo,hi);state_=1;r.data[0]=1;break;}
        case Feed:
            if(state_==1&&q.n&&decoder_.feed(reinterpret_cast<const char*>(q.data),q.n,r.data+1,capacity-1)){
                const unsigned n=decoder_.emitted();r.n=uint8_t(n+1);r.data[0]=1;
                remember(written_,r.data+1,n);written_+=n;
            }else state_=0;
            break;
        case Finish:
            if(state_==1&&!q.n&&decoder_.finish()&&rows_.setup(trace_.grid)&&written_==rows_.total){
                trace_.config=decoder_.config();trace_.rate=neptun_config::sample_rate(trace_.config);state_=2;r.data[0]=1;r.n=5;neptun_spectrum::put32(r.data+1,written_);
            }else state_=0;
            break;
        case Meta:
            if(state_==2&&!q.n)encode_meta(trace_,r,explicit_view_);
            break;
        case Page:
            if(state_==2&&q.n==1){const unsigned page=q.data[0],n=page_size(page);
                if(n){r.n=uint8_t(2+5*n);r.data[0]=1;r.data[1]=uint8_t(page);
                    for(unsigned i=0;i<n;++i){const unsigned x=page*page_columns+i;auto* d=r.data+2+5*i;
                        d[0]=trace_.level[x];neptun_spectrum::put32(d+1,trace_.key[x]);}}
            }break;
        case Abort:
            if(!q.n){state_=0;cached_=0;trace_.valid=false;r.data[0]=1;}
            break;
        case View:
            if(state_==2&&q.n==8&&trace_.set_view(neptun_spectrum::get32(q.data),neptun_spectrum::get32(q.data+4))){
                explicit_view_=true;
                const auto first=rows_.lower(trace_.grid,trace_.view_lo),end=rows_.lower(trace_.grid,trace_.view_hi);
                if(first==end||(first>=cache_first_&&end-cache_first_<=cached_)){
                    if(first==end||rows_.project(trace_,first,cache_+first-cache_first_,end-first))r.data[0]=1;else state_=0;
                }else{
                    constexpr unsigned block=neptun_khz::archive_block_size;
                    next_=first&~(block-1u);end_=(end+block-1u)&~(block-1u);
                    if(end_>rows_.total)end_=rows_.total;
                    const unsigned limit=capacity_&~(block-1u);
                    if(end_-next_<limit){const unsigned extra=((limit-(end_-next_))/2u)&~(block-1u);
                        next_=next_>extra?next_-extra:0;
                        const unsigned wanted=next_+limit;if(wanted>end_)end_=wanted<rows_.total?wanted:rows_.total;
                    }
                    cache_first_=next_;cached_=0;state_=3;r.n=9;r.data[0]=1;
                    neptun_spectrum::put32(r.data+1,next_);neptun_spectrum::put32(r.data+5,end_);
                }
            }break;
        case Load:
            if(state_==3&&q.n>4&&neptun_spectrum::get32(q.data)==next_&&q.n-4u<=end_-next_&&rows_.project(trace_,next_,q.data+4,q.n-4u)){
                remember(next_,q.data+4,q.n-4u);next_+=q.n-4u;if(next_==end_)state_=2;r.data[0]=1;
            }else state_=0;
            break;
        default:break;
        }return true;
    }
private:
    void remember(uint32_t offset,const uint8_t* data,unsigned n){
        if(!cache_||offset<cache_first_||offset-cache_first_!=cached_||cached_>=capacity_)return;
        const unsigned count=n<capacity_-cached_?n:capacity_-cached_;
        for(unsigned i=0;i<count;++i)cache_[cached_+i]=data[i];
        cached_+=count;if(count)dirty_=true;
    }
    neptun_khz::RpcTrace trace_{};neptun_khz::CsvDecoder decoder_;
    neptun_khz::ArchiveRows rows_{};uint8_t* cache_;unsigned capacity_,cached_{0};
    uint32_t cache_first_{0},written_{0},next_{0},end_{0},last_{0};uint8_t state_{0};bool dirty_{false},explicit_view_{false};
};
#endif
}
