// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_csv_wire {
constexpr unsigned page_columns=(capacity-2)/5;
static_assert(page_columns==28,"F13 bounded page extent");
inline bool valid_rate(uint32_t f){
    return f==20000000||f==10000000||f==5000000||f==2500000||f==1250000;
}
// Same compact trace metadata for producer and consumer, no native struct ABI.
inline void encode_meta(const neptun_a05::SavedTrace& t,Packet& p){
    const auto& c=t.config;p.n=20;p.data[0]=1;
    neptun_spectrum::put32(p.data+1,c.start_khz);
    neptun_spectrum::put32(p.data+5,c.stop_khz);
    neptun_spectrum::put32(p.data+9,t.rate);
    neptun_config::write_controls(p.data+13,c);
    if(t.view_hi){p.n=28;neptun_spectrum::put32(p.data+20,t.view_lo);neptun_spectrum::put32(p.data+24,t.view_hi);}
}
__attribute__((noipa)) inline bool decode_meta(neptun_a05::SavedTrace& t,const Packet& p){
    if(p.data[0]!=1||p.n!=(t.view_hi?28u:20u))return false;
    if(t.view_hi&&(neptun_spectrum::get32(p.data+20)!=t.view_lo||neptun_spectrum::get32(p.data+24)!=t.view_hi))return false;
    auto& c=t.config;c.start_khz=neptun_spectrum::get32(p.data+1);
    c.stop_khz=neptun_spectrum::get32(p.data+5);t.rate=neptun_spectrum::get32(p.data+9);
    neptun_config::read_controls(c,p.data+13);
    return valid_rate(t.rate)&&neptun_config::valid_request(c)&&
        neptun_config::configure_archive_grid(t.grid,c,t.rate);
}
inline unsigned page_size(unsigned page){
    const unsigned start=page*page_columns;
    if(start>=neptun_a05::plot_width)return 0;
    const unsigned remaining=neptun_a05::plot_width-start;
    return remaining<page_columns?remaining:page_columns;
}
__attribute__((noipa)) inline bool decode_page(neptun_a05::SavedTrace& t,const Packet& p,unsigned page){
    const unsigned n=page_size(page);
    if(!n||p.n!=2+5*n||p.data[0]!=1||p.data[1]!=page)return false;
    for(unsigned i=0;i<n;++i){
        const unsigned x=page*page_columns+i;const auto* d=p.data+2+5*i;
        const auto v=d[0];const auto k=neptun_spectrum::get32(d+1);
        if(v!=255){
            neptun_module::Tile tile{};
            const unsigned bin=k&2047u;
            if(v>80||!t.grid.tile(k>>11,tile)||bin<tile.first||bin>=tile.end||
                neptun_a05::marker_column(t.low(),t.high(),t.grid.bin(tile,bin))!=x)return false;
        }
        t.key[x]=k;t.level[x]=v;
    }
    return true;
}
#ifndef NEPTUN_CSV_CLIENT
class Service {
public:
    Service(uint8_t* cache=nullptr,unsigned capacity=0):decoder_(trace_),cache_(cache),capacity_(cache?capacity:0){}
    // Called only at the already-qualified RF ownership transition.
    bool release_cache(){const bool used=dirty_;dirty_=false;cached_=0;if(state_!=2)state_=0;return used;}
    // Every request consumes one separate monotonically increasing service ID.
    // Never changes the physical acquisition sequence or DMA lifecycle.
    bool execute(const Packet& q,Packet& r){
        if(!q.seq||q.seq<=last_)return false;
        last_=q.seq;r.seq=q.seq;r.op=q.op;r.n=1;r.data[0]=0;
        switch(q.op){
        case Begin:
            if(q.n!=0&&q.n!=8&&q.n!=28)return true;
            decoder_.restart();state_=0;written_=cached_=cache_first_=0;
            if(q.n==28){
                if(!trace_.set_view(neptun_spectrum::get32(q.data+20),neptun_spectrum::get32(q.data+24))||
                   !decode_meta(trace_,q)||!neptun_config::wide(trace_.config)||
                   trace_.rate!=neptun_config::sample_rate(trace_.config)||!rows_.setup(trace_.grid))return true;
                trace_.clear_levels();state_=4;
            }else{
                if(q.n&&!trace_.set_view(neptun_spectrum::get32(q.data),neptun_spectrum::get32(q.data+4)))return true;
                state_=1;
            }
            r.data[0]=1;break;
        case Feed:
            if(state_==4&&q.n&&project_and_remember(written_,q.data,q.n)){
                r.data[0]=1;
            }else if(state_==1&&q.n&&decoder_.feed(reinterpret_cast<const char*>(q.data),q.n,r.data+1,capacity-1)){
                const unsigned n=decoder_.emitted();r.n=uint8_t(n+1);r.data[0]=1;
                remember(written_,r.data+1,n);written_+=n;
            }else state_=0;
            break;
        case Finish:
            if((state_==4&&!q.n&&written_==rows_.total)||
               (state_==1&&!q.n&&decoder_.finish()&&rows_.setup(trace_.grid)&&written_==rows_.total)){
                trace_.valid=true;state_=2;r.data[0]=1;r.n=5;neptun_spectrum::put32(r.data+1,written_);
            }else state_=0;
            break;
        case Meta:
            if(state_==2&&!q.n)encode_meta(trace_,r);
            break;
        case Page:
            if(state_==2&&q.n==1){
                const unsigned page=q.data[0],n=page_size(page);
                if(n){r.n=uint8_t(2+5*n);r.data[0]=1;r.data[1]=uint8_t(page);
                    for(unsigned i=0;i<n;++i){const unsigned x=page*page_columns+i;auto* d=r.data+2+5*i;
                        d[0]=trace_.level[x];neptun_spectrum::put32(d+1,trace_.key[x]);}
                }
            }
            break;
        case Abort:
            if(!q.n){state_=0;cached_=0;r.data[0]=1;}
            break;
        case View:
            if(state_==2&&q.n==8&&trace_.set_view(neptun_spectrum::get32(q.data),neptun_spectrum::get32(q.data+4))){
                trace_.clear_levels();
                const auto first=rows_.lower(trace_.grid,trace_.low()),end=rows_.lower(trace_.grid,trace_.high());
                if(first==end||(first>=cache_first_&&end-cache_first_<=cached_)){
                    if(first==end||rows_.project(trace_,first,cache_+first-cache_first_,end-first))r.data[0]=1;
                }else{
                    const unsigned block=neptun_a05::archive_block_size;
                    next_=first&~(block-1u);end_=(end+block-1u)&~(block-1u);
                    if(end_>rows_.total)end_=rows_.total;
                    // Prefetch both sides, at most the existing DSP workspace.
                    const unsigned limit=capacity_&~(block-1u);
                    if(end_-next_<limit){
                        const unsigned extra=((limit-(end_-next_))/2u)&~(block-1u);
                        next_=next_>extra?next_-extra:0;
                        const unsigned wanted=next_+limit;
                        if(wanted>end_)end_=wanted<rows_.total?wanted:rows_.total;
                    }
                    cache_first_=next_;cached_=0;state_=3;r.n=9;r.data[0]=1;
                    neptun_spectrum::put32(r.data+1,next_);neptun_spectrum::put32(r.data+5,end_);
                }
            }
            break;
        case Load:
            if(state_==3&&q.n>4&&neptun_spectrum::get32(q.data)==next_&&q.n-4u<=end_-next_&&
               project_and_remember(next_,q.data+4,q.n-4u)){
                if(next_==end_)state_=2;
                r.data[0]=1;
            }else state_=0;
            break;
        default:break;
        }
        return true;
    }
private:
    __attribute__((noipa)) bool project_and_remember(uint32_t& offset,const uint8_t* data,unsigned n){
        if(!rows_.project(trace_,offset,data,n))return false;
        remember(offset,data,n);offset+=n;return true;
    }
    void remember(uint32_t offset,const uint8_t* data,unsigned n){
        if(!cache_||offset<cache_first_||offset-cache_first_!=cached_||cached_>=capacity_)return;
        const unsigned count=n<capacity_-cached_?n:capacity_-cached_;
        for(unsigned i=0;i<count;++i)cache_[cached_+i]=data[i];
        cached_+=count;if(count)dirty_=true;
    }
    neptun_a05::SavedTrace trace_{};
    neptun_a05::CsvDecoder decoder_;
    neptun_a05::ArchiveRows rows_{};
    uint8_t* cache_;unsigned capacity_,cached_{0};
    uint32_t cache_first_{0},written_{0},next_{0},end_{0};
    uint32_t last_{0};uint8_t state_{0};bool dirty_{false};
};
#endif
}
