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
        neptun_config::configure_grid(t.grid,c.start_khz,c.stop_khz,t.rate,neptun_config::fft_size(c),
            neptun_config::wide(c)?10000000u:t.rate,0);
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
    Service():decoder_(trace_){}
    // Every request consumes one separate monotonically increasing service ID.
    // Never changes the physical acquisition sequence or DMA lifecycle.
    bool execute(const Packet& q,Packet& r){
        if(!q.seq||q.seq<=last_)return false;
        last_=q.seq;r.seq=q.seq;r.op=q.op;r.n=1;r.data[0]=0;
        switch(q.op){
        case Begin:
            if(q.n!=0&&q.n!=8)return true;
            decoder_.restart();state_=0;
            if(q.n&&!trace_.set_view(neptun_spectrum::get32(q.data),neptun_spectrum::get32(q.data+4)))return true;
            state_=1;r.data[0]=1;break;
        case Feed:
            if(state_==1&&q.n&&decoder_.feed(reinterpret_cast<const char*>(q.data),q.n))r.data[0]=1;
            else state_=0;
            break;
        case Finish:
            if(state_==1&&!q.n&&decoder_.finish()){state_=2;r.data[0]=1;}else state_=0;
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
            if(!q.n){state_=0;r.data[0]=1;}
            break;
        default:break;
        }
        return true;
    }
private:
    neptun_a05::SavedTrace trace_{};
    neptun_a05::CsvDecoder decoder_;
    uint32_t last_{0};uint8_t state_{0};
};
#endif
}
