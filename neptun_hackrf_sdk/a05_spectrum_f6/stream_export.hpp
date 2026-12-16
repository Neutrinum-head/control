// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_export {
// F9 staging: native little-endian 32-bit words, explicit sizes, no padding.
struct CacheHeader {
    uint32_t words[12];
    __attribute__((noipa)) void set(const neptun_config::Channel& c,unsigned tiles){
        words[0]=0x3943534eu;words[1]=c.start_khz;words[2]=c.stop_khz;
        words[3]=neptun_config::sample_rate(c);words[4]=neptun_config::fft_size(c);
        words[5]=c.hann;words[6]=c.average;words[7]=c.lna;words[8]=c.vga;
        words[9]=c.amp;words[10]=tiles;words[11]=10000000u;
    }
    bool matches(const CacheHeader& h)const{for(unsigned i=0;i<12;++i)if(words[i]!=h.words[i])return false;return true;}
};
struct CacheTile {
    uint32_t index,seq,tick,digest;
    static __attribute__((noipa)) uint32_t hash(uint32_t index,uint32_t seq,uint32_t tick,const uint8_t* bins,unsigned n){
        uint32_t h=2166136261u;const uint32_t v[]={index,seq,tick,n};
        for(auto x:v)for(unsigned k=0;k<4;++k){h=(h^uint8_t(x))*16777619u;x>>=8;}
        for(unsigned k=0;k<n;++k)h=(h^bins[k])*16777619u;
        return h;
    }
    bool valid(unsigned i,const uint8_t* bins,unsigned n)const{
        return index==i&&seq&&digest==hash(index,seq,tick,bins,n);
    }
};
static_assert(sizeof(CacheHeader)==48&&sizeof(CacheTile)==16,"F9 cache wire extent");
// Explicit full-pass transaction. Caller owns file and validated RF data.
// END is emitted only after all ordered tiles and bins have been written.
class StreamCapture {
public:
    template<class Sink,bool Bulk=false>
    __attribute__((noipa)) bool begin(Sink& sink,const neptun_module::Grid& g,const neptun_config::Channel& c){
        active_=false;grid_=nullptr;next_=0;rows_=0;last_seq_=0;peak_level_=0;peak_hz_=0;partial_=0;
        if(!neptun_config::valid_request(c)||!g.count()||g.fft()!=neptun_config::fft_size(c)||
           g.low()!=neptun_mk::khz_hz(c.start_khz)*neptun_module::units||
           g.high()!=neptun_mk::khz_hz(c.stop_khz)*neptun_module::units)return false;
#if defined(NEPTUN_F10E_PACKED_METADATA)
        const uint32_t head[]={c.start_khz,c.stop_khz,neptun_config::sample_rate(c)};
        if(!literal(sink,Bulk?"NEPTUN_SPECTRUM_CSV,7\r\n":"NEPTUN_SPECTRUM_CSV,6\r\n")||!build_csv(sink)||
           !literal(sink,"recording,EXPLICIT_NEW_SWEEP\r\nacquisition,SEQUENTIAL_NOT_SIMULTANEOUS\r\n")||!common_csv(sink)||
           !literal(sink,"tune_api_status,UNAVAILABLE\r\nphysical_lo,UNVERIFIED\r\n")||
           !metadata(sink,keys_stream_5,head,3,2u|(2u<<2))||!kv(sink,"tiles",int64_t(g.count()))||!acquisition(sink,c)||
#else
        const int64_t head[]={neptun_mk::khz_hz(c.start_khz),neptun_mk::khz_hz(c.stop_khz),
            neptun_config::sample_rate(c),int64_t(g.count())};
        if(!literal(sink,Bulk?"NEPTUN_SPECTRUM_CSV,7\r\n":"NEPTUN_SPECTRUM_CSV,6\r\n")||!literal(sink,"build,NEPTUN-A05-F5-F6-DEV\r\nrecording,EXPLICIT_NEW_SWEEP\r\nacquisition,SEQUENTIAL_NOT_SIMULTANEOUS\r\nunits,dBFS_UNCAL\r\ncoverage,NOMINAL_UNQUALIFIED\r\ntune_api_status,UNAVAILABLE\r\nphysical_lo,UNVERIFIED\r\n")||
           !metadata(sink,keys_stream_5,head,4)||!acquisition(sink,c)||
#endif
           !literal(sink,"tile,bin,center_hz,nominal_hz,dbfs,first_seq,last_seq,m4_tick,limit\r\n"))return false;
        grid_=&g;active_=true;return true;
    }
    template<class Sink,bool Bulk=false>
    __attribute__((noipa)) bool append(Sink& sink,uint64_t index,const uint8_t* bins,unsigned count,
                uint32_t first,uint32_t last,uint32_t tick,unsigned limit=UINT32_MAX){
        neptun_module::Tile t{};
        if(!active_||index!=next_||!grid_->tile(index,t)||!bins||count!=grid_->fft()||
           count<128||count%128u||!first||last<first||last-first!=(Bulk?0u:count/128u-1u)||
           (last_seq_&&(last_seq_==UINT32_MAX||first!=last_seq_+1u)))return fail();
        for(unsigned k=0;k<count;++k)if(bins[k]>80)return fail();
        if(!limit||partial_>t.end-t.first)return fail();
        if(partial_&&(part_first_!=first||part_last_!=last||part_tick_!=tick))return fail();
        part_first_=first;part_last_=last;part_tick_=tick;
        for(unsigned k=t.first+partial_;k<t.end&&limit;++k,--limit,++partial_){
            const auto hz=int64_t((uint64_t(grid_->bin(t,k))+1024u)>>11u);
            const uint8_t v=bins[k];
            Line l;
#if defined(NEPTUN_F177_NATIVE_GEOMETRY_ACTIVE)
            l.field32(uint32_t(index)); // validated PRALINE tile count fits uint32_t
#else
            l.field(index);
#endif
            l.field32(k);l.field(t.center_hz);
            l.field(hz);l.power(v);l.ch(',');l.field32(first);l.field32(last);l.field32(tick);
            if(!write_bin_line(sink,l,v))return fail();
            if(!rows_||v>peak_level_){peak_level_=v;peak_hz_=hz;}
            ++rows_;
        }
        if(partial_==t.end-t.first){partial_=0;++next_;last_seq_=last;}
        return true;
    }
    bool partial()const{return partial_!=0;}
    template<class Sink>
    __attribute__((noipa)) bool finish(Sink& sink){
        if(!active_||next_!=grid_->count()||!rows_)return fail();
        active_=false;
        return kv(sink,"model_readback_ok",1)&&kv(sink,"peak_hz",peak_hz_)&&kv(sink,"END",rows_);
    }
private:
    bool fail(){active_=false;return false;}
    const neptun_module::Grid* grid_{};
#if defined(NEPTUN_F177_NATIVE_GEOMETRY_ACTIVE)
    uint32_t next_{};
#else
    uint64_t next_{};
#endif
    uint32_t rows_{},last_seq_{},part_first_{},part_last_{},part_tick_{};
    unsigned partial_{};
    int64_t peak_hz_{};
    uint8_t peak_level_{};
    bool active_{};
};
}
