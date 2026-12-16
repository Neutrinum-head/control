// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_export {
// F18 native archive: versioned little-endian words, fixed 10 MHz wide stride, header digest; old F9 RAW remains separate.
struct CacheHeader {
    uint32_t words[12];
    __attribute__((noipa)) void set(const neptun_config::Channel& c,unsigned tiles){
        words[0]=0x3150534eu;words[1]=c.start_khz;words[2]=c.stop_khz;
        words[3]=neptun_config::sample_rate(c);words[4]=neptun_config::fft_size(c);
        words[5]=c.hann;words[6]=c.average;words[7]=c.lna;words[8]=c.vga;
        words[9]=c.amp;words[10]=tiles;words[11]=digest();
    }
    __attribute__((noipa)) uint32_t digest()const{
        return neptun_mk::fnv_words(words,11);
    }
    bool matches(const CacheHeader& h)const{for(unsigned i=0;i<12;++i)if(words[i]!=h.words[i])return false;return true;}
    static uint32_t extent(unsigned tiles,unsigned fft){return 48u+tiles*(16u+fft);}
    bool valid_extent(uint64_t size)const{
        return words[10]&&words[10]<=710u&&words[4]>=256u&&words[4]<=2048u&&
            !(words[4]&(words[4]-1u))&&size==extent(words[10],words[4]);
    }
    __attribute__((noipa)) bool decode(neptun_config::Channel& c,neptun_module::Grid& grid)const{
        if(words[0]!=0x3150534eu||words[11]!=digest())return false;
        c.start_khz=words[1];c.stop_khz=words[2];
        unsigned shift=0;while(shift<3u&&(256u<<shift)!=words[4])++shift;
        c.fft_shift=uint8_t(shift);c.hann=uint8_t(words[5]);c.average=uint8_t(words[6]);
        c.lna=uint8_t(words[7]);c.vga=uint8_t(words[8]);c.amp=uint8_t(words[9]);
        if(!neptun_config::valid_request(c)||!neptun_config::wide(c)||
           !neptun_config::configure_archive_grid(grid,c,neptun_config::sample_rate(c)))return false;
        CacheHeader want;want.set(c,unsigned(grid.count()));return grid.count()<=710u&&matches(want);
    }
};
struct CacheTile {
    uint32_t index,seq,tick,digest;
    static uint32_t hash_seed(uint32_t index,uint32_t seq,uint32_t tick,unsigned n){
        const uint32_t v[]={index,seq,tick,n};
        return neptun_mk::fnv_words(v,4);
    }
    static uint32_t hash_bytes(uint32_t h,const uint8_t* bins,unsigned n){
        return neptun_mk::fnv_bytes(h,bins,n);
    }
    static __attribute__((noipa)) uint32_t hash(uint32_t index,uint32_t seq,uint32_t tick,const uint8_t* bins,unsigned n){
        return hash_bytes(hash_seed(index,seq,tick,n),bins,n);
    }
    bool valid(unsigned i,const uint8_t* bins,unsigned n)const{
        return index==i&&seq&&digest==hash(index,seq,tick,bins,n);
    }
};
static_assert(sizeof(CacheHeader)==48&&sizeof(CacheTile)==16,"F9 cache wire extent");
// Explicit full-pass transaction. Caller owns file and validated RF data.
// END is emitted only after all ordered tiles and bins have been written.
class StreamCapture {
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
    using Index=neptun_module::TileIndex;
#else
    using Index=uint64_t; // legacy SDK header remains source-compatible
#endif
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
    template<class Sink,bool Bulk=false,bool Owned=false>
    __attribute__((noipa)) bool append(Sink& sink,Index index,const uint8_t* bins,unsigned count,
                uint32_t first,uint32_t last,uint32_t tick,unsigned limit=UINT32_MAX,const ExportLease* lease=nullptr,uint32_t token=0){
        neptun_module::Tile t{};
        if(!active_||index!=next_||!grid_->tile(index,t)||!bins||count!=grid_->fft()||
           count<128||count%128u||!first||last<first||last-first!=(Bulk?0u:count/128u-1u)||
           (last_seq_&&(last_seq_==UINT32_MAX||first!=last_seq_+1u)))return fail();
        if constexpr(Owned){
            if(!lease||!lease->matches(token,bins,count,first,tick,uint32_t(index)))return fail();
        }else if(lease){if(!lease->matches(token,bins,count,first,tick,uint32_t(index)))return fail();}
        else for(unsigned k=0;k<count;++k)if(bins[k]>80)return fail();
        if(!limit||partial_>t.end-t.first)return fail();
        if(partial_&&(part_first_!=first||part_last_!=last||part_tick_!=tick))return fail();
        part_first_=first;part_last_=last;part_tick_=tick;
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
        auto frequency=grid_->bin(t,t.first+partial_);
        const auto frequency_step=grid_->step();
#endif
        for(unsigned k=t.first+partial_;k<t.end&&limit;++k,--limit,++partial_){
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
            const auto hz=int64_t((uint64_t(frequency)+1024u)>>11u);
            frequency+=frequency_step;
#else
            const auto hz=int64_t((uint64_t(grid_->bin(t,k))+1024u)>>11u);
#endif
            const uint8_t v=bins[k];
            Line l;
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
            l.field32(index);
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
    Index next_{};
    uint32_t rows_{},last_seq_{},part_first_{},part_last_{},part_tick_{};
    unsigned partial_{};
    int64_t peak_hz_{};
    uint8_t peak_level_{};
    bool active_{};
};
}
