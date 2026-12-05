// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_export {
// Explicit full-pass transaction. Caller owns file and validated RF data.
// END is emitted only after all ordered tiles and bins have been written.
class StreamCapture {
public:
    template<class Sink>
    __attribute__((noipa)) bool begin(Sink& sink,const neptun_module::Grid& g,const neptun_config::Channel& c){
        active_=false;grid_=nullptr;next_=0;rows_=0;last_seq_=0;peak_level_=0;peak_hz_=0;
        if(!neptun_config::valid_request(c)||!g.count()||g.fft()!=neptun_config::fft_size(c)||
           g.low()!=int64_t(c.start_khz)*1000*neptun_module::units||
           g.high()!=int64_t(c.stop_khz)*1000*neptun_module::units)return false;
        const int64_t head[]={int64_t(c.start_khz)*1000,int64_t(c.stop_khz)*1000,
            neptun_config::sample_rate(c),int64_t(g.count())};
        if(!literal(sink,"NEPTUN_SPECTRUM_CSV,6\r\nbuild,NEPTUN-A05-F5-F6-DEV\r\nrecording,EXPLICIT_NEW_SWEEP\r\nacquisition,SEQUENTIAL_NOT_SIMULTANEOUS\r\nunits,dBFS_UNCAL\r\ncoverage,NOMINAL_UNQUALIFIED\r\ntune_api_status,UNAVAILABLE\r\nphysical_lo,UNVERIFIED\r\n")||
           !metadata(sink,"start_hz\0stop_hz\0sample_rate_hz\0tiles",head,4)||!acquisition(sink,c)||
           !literal(sink,"tile,bin,center_hz,nominal_hz,dbfs,first_seq,last_seq,m4_tick,limit\r\n"))return false;
        grid_=&g;active_=true;return true;
    }
    template<class Sink>
    __attribute__((noipa)) bool append(Sink& sink,uint64_t index,const uint8_t* bins,unsigned count,
                uint32_t first,uint32_t last,uint32_t tick){
        neptun_module::Tile t{};
        if(!active_||index!=next_||!grid_->tile(index,t)||!bins||count!=grid_->fft()||
           count<128||count%128u||!first||last<first||last-first!=count/128u-1u||
           (last_seq_&&(last_seq_==UINT32_MAX||first!=last_seq_+1u)))return fail();
        for(unsigned k=0;k<count;++k)if(bins[k]>80)return fail();
        for(unsigned k=t.first;k<t.end;++k){
            const auto hz=int64_t((uint64_t(grid_->bin(t,k))+1024u)>>11u);
            const uint8_t v=bins[k];
            Line l;l.u32(uint32_t(index));l.ch(',');l.u32(k);l.ch(',');l.s64(t.center_hz);l.ch(',');
            l.s64(hz);l.ch(',');l.power(v);l.ch(',');l.u32(first);l.ch(',');l.u32(last);l.ch(',');l.u32(tick);l.ch(',');
            if(!write_bin_line(sink,l,v))return fail();
            if(!rows_||v>peak_level_){peak_level_=v;peak_hz_=hz;}
            ++rows_;
        }
        ++next_;last_seq_=last;return true;
    }
    template<class Sink>
    __attribute__((noipa)) bool finish(Sink& sink){
        if(!active_||next_!=grid_->count()||!rows_)return fail();
        active_=false;
        return kv(sink,"model_readback_ok",1)&&kv(sink,"peak_hz",peak_hz_)&&kv(sink,"END",rows_);
    }
private:
    bool fail(){active_=false;return false;}
    const neptun_module::Grid* grid_{};
    uint64_t next_{};
    uint32_t rows_{},last_seq_{};
    int64_t peak_hz_{};
    uint8_t peak_level_{};
    bool active_{};
};
}
