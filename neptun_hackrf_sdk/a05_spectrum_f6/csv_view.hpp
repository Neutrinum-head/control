// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_a05 {
// Bounded, read-only CSV v5/v6 decoder. Keep a measured max-bin index per
// visible column; preserve exact nominal bin coordinates, never interpolate data.
struct SavedTrace {
    neptun_config::Channel config{};
    neptun_module::Grid grid{};
    uint32_t rate{0},view_lo{0},view_hi{0};
    uint32_t key[plot_width]{};
    uint8_t level[plot_width]{};
    bool valid{false},native{false};
    __attribute__((noipa)) void reset(){valid=false;native=false;rate=0;view_lo=view_hi=0;config=neptun_config::Channel{};for(unsigned i=0;i<plot_width;++i)level[i]=255;}
    __attribute__((noipa)) neptun_module::Frequency frequency(unsigned x)const{
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
        return grid.key_frequency(key[x]);
#else
        neptun_module::Tile t{};
        return grid.tile(key[x]>>11,t)?grid.bin(t,key[x]&2047u):0;
#endif
    }
    void clear_levels(){for(auto& x:level)x=255;}
    bool set_view(uint32_t lo,uint32_t hi){if(hi<=lo||hi>neptun_config::max_khz)return false;view_lo=lo;view_hi=hi;return true;}
    neptun_module::Frequency low()const{return view_hi?neptun_mk::khz_hz(view_lo)*neptun_module::units:grid.low();}
    neptun_module::Frequency high()const{return view_hi?neptun_mk::khz_hz(view_hi)*neptun_module::units:grid.high();}
    bool view_matches(const neptun_config::Channel& c)const{
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
        return (view_hi?view_lo:grid.low_khz())==c.start_khz&&(view_hi?view_hi:grid.high_khz())==c.stop_khz;
#else
        return view_hi?(view_lo==c.start_khz&&view_hi==c.stop_khz):(grid.low()==neptun_mk::khz_hz(c.start_khz)*neptun_module::units&&grid.high()==neptun_mk::khz_hz(c.stop_khz)*neptun_module::units);
#endif
    }
    bool same_rf(const neptun_config::Channel& c,uint32_t fs)const{return rate==fs&&neptun_config::same_acquisition(config,c);}
    __attribute__((noipa)) bool compatible(const neptun_config::Channel& c,uint32_t fs)const{
        const auto& a=config;
        return valid&&rate==fs&&a.start_khz==c.start_khz&&a.stop_khz==c.stop_khz&&a.lna==c.lna&&a.vga==c.vga&&
            a.amp==c.amp&&a.hann==c.hann&&a.fft_shift==c.fft_shift&&a.average==c.average;
    }
    __attribute__((noinline,noclone)) void add_key(unsigned x,uint32_t k,uint8_t v){
        if(x<plot_width&&(level[x]==255||v>level[x])){level[x]=v;key[x]=k;}
    }
    void add(unsigned tile,unsigned bin,neptun_module::Frequency f,uint8_t v){
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
        (void)f;project_run(tile*2048u+bin,&v,1);
#else
        add_key(marker_column(low(),high(),f),tile*2048u+bin,v);
#endif
    }
    // Shared exact max-bin projection for raw tiles and compact-row archives.
    // Caller validates the complete extent and level domain before entering.
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
    struct RunContext {SavedTrace* trace;uint32_t key;};
    static void accept_run(void* opaque,size_t column,unsigned peak,uint8_t value){
        auto& ctx=*static_cast<RunContext*>(opaque);
        ctx.trace->add_key(unsigned(column),ctx.key+peak,value);
    }
    // Specialized compact-key adapter does not need an already expanded frequency.
    __attribute__((noipa)) void project_run(uint32_t key,const uint8_t* bins,unsigned n){
        RunContext ctx{this,key};
        neptun_module::project_key_runs(grid,view_hi?view_lo:grid.low_khz(),
            view_hi?view_hi:grid.high_khz(),key>>11,key&2047u,bins,n,&ctx,accept_run);
    }
    void project_run(uint32_t key,neptun_module::Frequency,const uint8_t* bins,unsigned n){
        project_run(key,bins,n);
    }
#else
    __attribute__((noipa)) void project_run(uint32_t key,neptun_module::Frequency f,const uint8_t* bins,unsigned n){
        const auto step=grid.step(),lo=low(),hi=high();
        for(unsigned i=0;i<n&&f<hi;++i,f+=step)
            if(f>=lo)add_key(marker_column(lo,hi,f),key+i,bins[i]);
    }
#endif
    __attribute__((noipa)) bool project_slice(unsigned index,const neptun_module::Tile& t,unsigned first,const uint8_t* bins,unsigned n){
        if(!bins||first>grid.fft()||n>grid.fft()-first)return false;
        for(unsigned i=0;i<n;++i)if(bins[i]>80)return false;
        const unsigned k=first>t.first?first:t.first,end=first+n<t.end?first+n:t.end;
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
        if(k<end)project_run(index*2048u+k,bins+(k-first),end-k);
#else
        if(k<end)project_run(index*2048u+k,grid.bin(t,k),bins+(k-first),end-k);
#endif
        return true;
    }
    bool project_tile(unsigned index,const uint8_t* bins,unsigned n){
        neptun_module::Tile t{};
        return n==grid.fft()&&grid.tile(index,t)&&project_slice(index,t,0,bins,n);
    }
};
// Exact half-open tile range. Both endpoints use the qualified Grid edges.
// Two binary searches, bounded independently of the width of a capture.
__attribute__((noipa)) inline bool raw_tile_range(const neptun_module::Grid& g,int64_t lo,int64_t hi,unsigned& first,unsigned& end){
    if(hi<=lo||!g.count()||g.count()>710u)return false;
    unsigned a=0,b=unsigned(g.count());neptun_module::Tile t{};
    while(a<b){
        const unsigned mid=a+(b-a)/2u;
        if(!g.tile(mid,t))return false;
        if(t.high_hz<=lo)a=mid+1u;else b=mid;
    }
    first=a;b=unsigned(g.count());
    while(a<b){
        const unsigned mid=a+(b-a)/2u;
        if(!g.tile(mid,t))return false;
        if(t.low_hz<hi)a=mid+1u;else b=mid;
    }
    end=a;return true;
}
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
// Integral-kHz PRALINE view: exact half-open tile range, no repeated
// construction of 64-bit Tile geometry. Legacy Hz API remains unchanged.
inline __attribute__((noipa)) bool raw_tile_range_khz(const neptun_module::Grid& g,uint32_t lo,uint32_t hi,unsigned& first,unsigned& end){
    if(hi<=lo||hi>7100000u||!g.count()||g.count()>710u)return false;
    const int32_t center=g.center2(0),pitch=g.center2(1)-center;
    const int32_t edge=center-pitch/2;
    first=lo<=g.low_khz()?0u:lo>=g.high_khz()?g.count():uint32_t(int32_t(lo*2u)-edge)/uint32_t(pitch);
    end=hi<=g.low_khz()?0u:hi>=g.high_khz()?g.count():(uint32_t(int32_t(hi*2u)-edge)+uint32_t(pitch)-1u)/uint32_t(pitch);
    return true;
}
#endif
// Session cache: only genuine included bins, no synthetic padding in the
// logical row stream. The first/last tiles may be cropped. Interior tiles
// have the same number of bins because Grid validates an integral stride.
struct ArchiveRows {
    uint32_t first_count{},stride{},total{},first_bin{};
    neptun_module::Frequency first_frequency{};
    bool setup(const neptun_module::Grid& g){
        neptun_module::Tile a{},z{};
        const auto count=g.count();
        if(!count||count>710u||!g.tile(0,a)||!g.tile(count-1u,z))return false;
        first_bin=a.first;first_count=a.end-a.first;total=first_count;stride=0;
        first_frequency=g.bin(a,first_bin);
        if(count>1){
            // Same exact rate checks in grid units. FFT is a power of two.
            const unsigned fft=g.fft();
            if(fft<256u||fft>2048u||(fft&(fft-1u)))return false;
            const uint32_t step20=160000000u/(fft>>8u);
            const auto step=g.step();
            if(step!=step20&&step!=step20/2u)return false;
            stride=fft>>(step==step20);
            const unsigned inner=(fft-stride)/2;
            if(!first_count||a.end!=inner+stride||z.first!=inner||z.end<=z.first)return false;
            total+=(uint32_t(count)-2u)*stride+z.end-z.first;
            if(g.bin(z,z.end-1)!=first_frequency+(total-1u)*g.step())return false;
        }
        return true;
    }
    __attribute__((noinline,noclone)) uint32_t lower(const neptun_module::Grid& g,neptun_module::Frequency f)const{
        uint32_t a=0,b=total;
        while(a<b){const auto m=a+(b-a)/2;if(first_frequency+m*g.step()<f)a=m+1;else b=m;}
        return a;
    }
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
    // setup() proves a contiguous uniform row stream. Rate is the validated
    // original acquisition rate in kHz. Split the product before multiplying.
    __attribute__((noipa)) uint32_t lower_uniform(const neptun_module::Grid& g,uint32_t f,uint32_t rate_khz)const{
        if(f<=g.low_khz())return 0;
        if(f>=g.high_khz())return total;
        const uint32_t d=uint32_t(int32_t(f*2u)-g.center2(0)+int32_t(rate_khz));
        const uint32_t den=rate_khz*2u,q=d/den,r=d-q*den;
        const uint32_t fft=g.fft(),bin=q*fft+(r*fft+den-1u)/den;
        if(bin<=first_bin)return 0;
        const uint32_t row=bin-first_bin;return row<total?row:total;
    }
#endif
    bool project(SavedTrace& t,uint32_t offset,const uint8_t* data,unsigned n)const{
        if(!data||offset>total||n>total-offset)return false;
        for(unsigned i=0;i<n;++i)if(data[i]>80)return false;
#if !defined(NEPTUN_F187_PRALINE_GEOMETRY)
        const auto step=t.grid.step();
        auto f=first_frequency+offset*step;
#endif
        while(n){
            unsigned index=0,bin=first_bin+offset,available=first_count-offset;
            if(offset>=first_count){
                if(!stride)return false;
                const unsigned within=(offset-first_count)%stride;
                index=1+(offset-first_count)/stride;
                bin=(t.grid.fft()-stride)/2+within;available=stride-within;
            }
            const unsigned run=n<available?n:available;
#if defined(NEPTUN_F187_PRALINE_GEOMETRY)
            t.project_run(index*2048u+bin,data,run);
#else
            t.project_run(index*2048u+bin,f,data,run);f+=run*step;
#endif
            offset+=run;data+=run;n-=run;
        }
        return true;
    }
};
constexpr unsigned archive_block_size=128;
struct ArchiveBlock {
    uint32_t digest;
    uint8_t bins[archive_block_size];
    uint32_t hash(uint32_t index)const{
        return neptun_mk::fnv_bytes(neptun_mk::fnv_words(&index,1),bins,sizeof bins);
    }
};
static_assert(sizeof(ArchiveBlock)==132,"F17 checked binary block extent");
#ifndef NEPTUN_CSV_CLIENT
__attribute__((noipa)) inline bool csv_equal(const char* a,const char* b){while(*a&&*a==*b){++a;++b;}return *a==*b;}
__attribute__((noipa)) inline bool csv_int(const char* p,int64_t& out){
    bool neg=*p=='-';if(neg)++p;if(!*p)return false;
    int64_t n=0;for(;*p;++p){if(*p<'0'||*p>'9'||n>10000000000LL)return false;n=n*10+(*p-'0');}
    out=neg?-n:n;return true;
}
__attribute__((noipa)) inline bool csv_khz(char* p,uint32_t& v){
    if(csv_equal(p,"0")){v=0;return true;}
    unsigned n=0;while(p[n])++n;
    if(n<4||n>10||p[n-1]!='0'||p[n-2]!='0'||p[n-3]!='0')return false;
    p[n-3]=0;int64_t x=0;
    if(!csv_int(p,x)||x<0||x>neptun_config::max_khz)return false;
    v=uint32_t(x);return true;
}
// The CSV range checks precede every narrowing. Keep the original signed
// decimal reader, including its accepted leading zeros and negative zero.
__attribute__((noipa)) inline bool csv_u32(const char* p,uint32_t& out){
    int64_t v=0;if(!csv_int(p,v)||v<0||v>UINT32_MAX)return false;out=uint32_t(v);return true;
}
__attribute__((noipa)) inline bool csv_expected(const char* p,int64_t expected){
    int64_t v=0;return csv_int(p,v)&&v==expected;
}
class CsvDecoder {
public:
    explicit CsvDecoder(SavedTrace& t):trace_(t){restart();}
    void restart(){trace_.reset();tile_={};first_seq_=last_seq_=tick_=rows_=0;len_=version_=fields_=headers_=tiles_=tile_id_=bin_=footer_=0;peak_hz_=0;peak_level_=0;data_=done_=failed_=false;}
    unsigned emitted()const{return emitted_count_;}
    bool feed(const char* p,unsigned n,uint8_t* out=nullptr,unsigned capacity=0){
        emitted_=out;emitted_capacity_=capacity;emitted_count_=0;
        for(unsigned i=0;i<n;++i){
            if(done_||failed_)return fail();
            const char c=p[i];
            if(c=='\n'){
                if(len_&&line_[len_-1]=='\r')--len_;
                line_[len_]=0;
                if(!line(len_))return fail();
                len_=0;
            }else{
                if(len_>=sizeof(line_)-1||((unsigned char)c<32&&c!='\r'))return fail();
                line_[len_++]=c;
            }
        }
        return true;
    }
    bool finish(){trace_.valid=!failed_&&done_&&!len_&&rows_!=0;return trace_.valid;}
private:
    bool fail(){failed_=true;trace_.valid=false;return false;}
    __attribute__((noipa)) bool meta(char* name,char* value){
        auto& c=trace_.config;unsigned id=1;
        static constexpr char names[]="start_hz\0stop_hz\0sample_rate_hz\0fft_size\0window_code\0average_blocks\0lna_db\0vga_db\0rf_amp\0units\0tiles\0scale_depth_db";
        const char* p=names;
        while(!csv_equal(name,p)){while(*p++){}if(++id>12)return true;}
        const unsigned mask=1u<<id;if(fields_&mask)return false;fields_|=mask;
        if(id==1||id==2)return csv_khz(value,id==1?c.start_khz:c.stop_khz);
        if(id==10)return csv_equal(value,"dBFS_UNCAL");
        uint32_t v=0;if(!csv_u32(value,v)||v>20000000u)return false;
        if(id==3){const unsigned f=v;if(f!=20000000&&f!=10000000&&f!=5000000&&f!=2500000&&f!=1250000)return false;trace_.rate=f;}
        else if(id==4){if(v!=256&&v!=512&&v!=1024&&v!=2048)return false;c.fft_shift=v==256?0:v==512?1:v==1024?2:3;}
        else if(id==5){if(v>2)return false;c.hann=uint8_t(v);}
        else if(id==6){if(v!=1&&v!=2&&v!=4&&v!=8)return false;c.average=uint8_t(v);}
        else if(id==7){if(v>40)return false;c.lna=uint8_t(v);}
        else if(id==8){if(v>62)return false;c.vga=uint8_t(v);}
        else if(id==9){if(v>1)return false;c.amp=uint8_t(v);}
        else if(id==11){if(v<1||v>710)return false;tiles_=unsigned(v);}
        else if(id==12){if(v!=40&&v!=60&&v!=80)return false;c.depth=uint8_t(v);}
        return true;
    }
    bool start_rows(){
        auto& c=trace_.config;
        if((fields_&2046u)!=2046u||!neptun_config::valid_request(c)||!trace_.rate)return false;
        const bool wide=version_>=6;
        if(wide!=neptun_config::wide(c)||(!wide&&uint32_t(c.stop_khz-c.start_khz)*1000u>trace_.rate))return false;
        if(!neptun_config::configure_archive_grid(trace_.grid,c,trace_.rate))return false;
        if(wide&&(!(fields_&(1u<<11))||tiles_!=trace_.grid.count()))return false;
        if(!trace_.grid.tile(0,tile_))return false;
        tile_id_=0;bin_=wide?tile_.first:0;data_=true;return true;
    }
    __attribute__((noipa)) bool row(char** part,unsigned n){
        const bool wide=version_>=6;
        if(n!=(wide?9u:5u)||tile_id_>=trace_.grid.count())return false;
        const unsigned index=wide?1:0, freq=wide?3:1, power=wide?4:2;
        int64_t level_db=0,nominal=0;
        if(!csv_expected(part[index],bin_)||!csv_int(part[power],level_db)||level_db< -80||level_db>0)return false;
        if(wide){
            uint32_t first=0,last=0,tick=0;
            if(!csv_expected(part[0],tile_id_)||!csv_expected(part[2],tile_.center_hz)||
               !csv_u32(part[5],first)||!first||!csv_u32(part[6],last)||last<first||
               last-first!=(version_==7?0u:trace_.grid.fft()/128u-1u)||!csv_u32(part[7],tick))return false;
            if(bin_==tile_.first){
                if(last_seq_&&(last_seq_==UINT32_MAX||first!=last_seq_+1u))return false;
                first_seq_=first;last_seq_=last;tick_=tick;
            }else if(first!=first_seq_||last!=last_seq_||tick!=tick_)return false;
        }
        const auto f=trace_.grid.bin(tile_,bin_);
        const int64_t hz=f<0?-(((-f)+1024)>>11):(f+1024)>>11;
        if(!csv_int(part[freq],nominal)||nominal<hz-1||nominal>hz+1)return false;
        const bool included=f>=trace_.grid.low()&&f<trace_.grid.high();
        if(!wide&&!csv_expected(part[3],int(included)))return false;
        if(wide&&!included)return false;
        const uint8_t level=uint8_t(level_db+80);
        if(!csv_equal(part[n-1],level==0?"FLOOR":level==80?"CEILING":"NONE"))return false;
        if(included){
            if(emitted_){if(emitted_count_>=emitted_capacity_)return false;emitted_[emitted_count_++]=level;}
            trace_.add(tile_id_,bin_,f,level);
        }
        if(wide&&(!rows_||level>peak_level_)){peak_level_=level;peak_hz_=hz;}
        ++rows_;++bin_;
        if(bin_==(wide?tile_.end:trace_.grid.fft())){
            ++tile_id_;
            if(tile_id_<trace_.grid.count()){
                if(!trace_.grid.tile(tile_id_,tile_))return false;
                bin_=tile_.first;
            }
        }
        return true;
    }
    __attribute__((noipa)) bool line(unsigned len){
        if(!len)return false;
        char* part[9];unsigned n=1;part[0]=line_;
        for(unsigned i=0;i<len;++i){
            if(line_[i]=='\r')return false;
            if(line_[i]==','){if(n==9)return false;line_[i]=0;part[n++]=line_+i+1;}
        }
        if(!version_){
            if(n!=2||!csv_equal(part[0],"NEPTUN_SPECTRUM_CSV")||(!csv_equal(part[1],"5")&&!csv_equal(part[1],"6")&&!csv_equal(part[1],"7")))return false;
            version_=unsigned(part[1][0]-'0');return true;
        }
        if(!data_){
            if(csv_equal(part[0],version_==5?"bin":"tile")){
                const char* expected=version_==5?"nominal_hz":"bin";
                return n==(version_==5?5u:9u)&&csv_equal(part[1],expected)&&start_rows();
            }
            return ++headers_<=64&&n==2&&meta(part[0],part[1]);
        }
        if(version_>=6&&tile_id_==trace_.grid.count()&&footer_<2){
            int64_t x=0;
            if(n!=2||!csv_int(part[1],x))return false;
            if(footer_==0){if(!csv_equal(part[0],"model_readback_ok")||x!=1)return false;}
            else if(!csv_equal(part[0],"peak_hz")||x!=peak_hz_)return false;
            ++footer_;return true;
        }
        if(csv_equal(part[0],"END")){
            int64_t x=0;if(n!=2||!csv_int(part[1],x)||x!=rows_||tile_id_!=trace_.grid.count()||!rows_)return false;
            done_=true;return true;
        }
        return row(part,n);
    }
    SavedTrace& trace_;
    neptun_module::Tile tile_{};
    uint32_t first_seq_{0},last_seq_{0},tick_{0},rows_{0};
    unsigned len_{0},version_{0},fields_{0},headers_{0},tiles_{0},tile_id_{0},bin_{0},footer_{0};
    int64_t peak_hz_{0};uint8_t peak_level_{0};
    bool data_{false},done_{false},failed_{false};
    uint8_t* emitted_{nullptr};unsigned emitted_capacity_{0},emitted_count_{0};
    char line_[128]{};
};
#endif
__attribute__((noipa)) inline bool read_saved_column(const void* source,unsigned x,neptun_module::Column& out){
    const auto& saved=*static_cast<const SavedTrace*>(source);
    if(x>=plot_width||saved.level[x]>80)return false;
    out.frequency=saved.frequency(x);out.generation=1;out.level=saved.level[x];out.valid=true;
    return true;
}
__attribute__((noipa)) inline bool saved_peak(const SavedTrace& saved,neptun_module::Peak& out){
    if(!saved.valid)return false;
    unsigned best=plot_width;
    for(unsigned x=0;x<plot_width;++x)
        if(saved.level[x]<=80&&(best==plot_width||saved.level[x]>saved.level[best]))best=x;
    if(best==plot_width)return false;
    out.column=best;return read_saved_column(&saved,best,out.sample);
}
inline void saved_runs(const SavedTrace& saved,ColumnRun* runs,unsigned depth,unsigned h){
    raster_read(&saved,read_saved_column,runs,depth,h,saved.grid.step(),
        saved.high()-saved.low()>=saved.grid.step()*plot_width);
}
}
