// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "native_records.hpp"
namespace neptun_khz {
// One new CSV schema, all frequencies in integer kHz except sample rate
// (samples/s). Tile/bin is the exact coordinate, nominal_khz is only a label.
// Narrow exports retain every FFT bin; wide exports retain included bins.
// Both use identical rows and a single streaming parser. No legacy decoder.
struct CsvLine {
    char data[192];unsigned len{};bool ok{true};
    void ch(char c){if(len<sizeof data)data[len++]=c;else ok=false;}
    void text(const char* p){while(*p)ch(*p++);}
    void u32(uint32_t v){char d[10];unsigned n=0;do{const uint32_t q=v/10u;d[n++]=char('0'+v-q*10u);v=q;}while(v);while(n)ch(d[--n]);}
    void s32(int32_t v){if(v<0){ch('-');u32(0u-uint32_t(v));}else u32(uint32_t(v));}
    void field(uint32_t v){ch(',');u32(v);}void signed_field(int32_t v){ch(',');s32(v);}
    template<class Sink> bool emit(Sink& sink){ch('\r');ch('\n');return ok&&sink(data,len);}
};
inline bool equal_text(const char* a,const char* b){while(*a&&*a==*b){++a;++b;}return *a==*b;}
inline bool parse_u32(const char* p,uint32_t& out){if(!*p)return false;uint32_t v=0;for(;*p;++p){if(*p<'0'||*p>'9')return false;const unsigned d=unsigned(*p-'0');if(v>429496729u||(v==429496729u&&d>5))return false;v=v*10u+d;}out=v;return true;}
inline bool parse_s32(const char* p,int32_t& out){const bool neg=*p=='-';if(neg)++p;uint32_t v;if(!parse_u32(p,v)||v>2147483647u)return false;out=neg?-int32_t(v):int32_t(v);return true;}
inline bool valid_rate(uint32_t fs){return fs==1250000u||fs==2500000u||fs==5000000u||fs==10000000u||fs==20000000u;}
inline bool csv_grid(Grid& g,const Channel& c,uint32_t fs,unsigned mode){
    if(mode>1||!neptun_config::valid_request(c)||!valid_rate(fs)||fs!=neptun_config::sample_rate(c)||bool(mode)!=neptun_config::wide(c))return false;
    return g.configure(c.start_khz,c.stop_khz,fs,neptun_config::fft_size(c),mode?10000000u:fs)&&g.count<=710u&&(mode||g.count==1);
}
// Header diagnostic flags describe information, not qualified physical LO.
// RF retirement and model readback still gate the caller's finish operation.
struct CsvDiag {Diagnostic d{};uint8_t cal_count{};bool estimate_valid{};int32_t estimate_dbm10{};};
inline bool valid_diag(const CsvDiag& x,const Channel& c,const Grid& g){
    const auto& d=x.d;
    if(d.ref.khz>max_khz||d.ref.input_dbm<-120||d.ref.input_dbm>-20||d.dbfs<-80||d.dbfs>0||x.cal_count>2)return false;
    if(d.ref.enabled&&(!neptun_config::valid(c)||!valid_ref(d.ref,c)))return false;
    if(d.peak_valid&&(!valid_key(g,d.peak_key)||!d.seq||!d.model_ok||d.rate!=neptun_config::sample_rate(c)))return false;
    if(x.estimate_valid&&(x.cal_count!=2||!d.peak_valid||!d.ref.enabled||x.estimate_dbm10< -1200||x.estimate_dbm10>0))return false;
    return true;
}
constexpr const char* csv_columns="tile,bin,nominal_khz,dbfs,in_requested,seq,tick,limit";
class CsvWriter {
public:
    template<class Sink> bool begin(Sink& sink,const Channel& c,uint32_t fs,const CsvDiag& diag={}){
        active_=false;next_=partial_=rows_=last_seq_=part_seq_=part_tick_=peak_key_=0;peak_level_=0;have_peak_=false;mode_=neptun_config::wide(c)?1u:0u;
        if(!csv_grid(grid_,c,fs,mode_)||!valid_diag(diag,c,grid_))return false;
        CsvLine l;l.text("NEPTUN_SPECTRUM_CSV,8");if(!l.emit(sink))return false;
        l={};l.text("GEOMETRY");const uint32_t geometry[]={c.start_khz,c.stop_khz,fs,grid_.fft,grid_.width,c.step_khz,c.lna,c.vga,c.amp,c.hann,c.average,c.depth,mode_};for(auto v:geometry)l.field(v);
        if(!l.emit(sink))return false;
        const auto& d=diag.d;l={};l.text("DIAG");l.field(d.model_ok);l.field(d.seq);l.field(d.rate);l.field(d.ref.enabled);l.field(d.ref.khz);l.signed_field(d.ref.input_dbm);l.field(d.peak_valid);l.field(d.peak_key);l.signed_field(d.dbfs);l.field(diag.cal_count);l.field(diag.estimate_valid);l.signed_field(diag.estimate_dbm10);
        if(!l.emit(sink))return false;
        l={};l.text(csv_columns);if(!l.emit(sink))return false;active_=true;return true;
    }
    bool partial()const{return partial_!=0;}
    unsigned partial_rows()const{return partial_;}
    template<class Sink> bool append(Sink& sink,uint32_t index,const uint8_t* bins,unsigned n,uint32_t seq,uint32_t tick,unsigned limit=UINT32_MAX){
        Tile t{};if(!active_||index!=next_||!grid_.tile(index,t)||!bins||n!=grid_.fft||!seq||!limit)return fail();
        if(last_seq_&&(last_seq_==UINT32_MAX||seq!=last_seq_+1u))return fail();
        for(unsigned k=0;k<n;++k)if(bins[k]>80)return fail();
        const unsigned first=mode_?t.first:0,end=mode_?t.end:n;
        if(partial_>end-first||(partial_&&(seq!=part_seq_||tick!=part_tick_)))return fail();
        part_seq_=seq;part_tick_=tick;
        for(unsigned k=first+partial_;k<end&&limit;++k,--limit,++partial_){
            const bool included=k>=t.first&&k<t.end;const uint8_t v=bins[k];const auto key=Grid::key(index,k);
            CsvLine l;l.u32(index);l.field(k);l.signed_field(grid_.label_khz(t.center2,k));l.signed_field(int(v)-80);l.field(included);l.field(seq);l.field(tick);l.ch(',');l.text(v==0?"FLOOR":v==80?"CEILING":"NONE");
            if(!l.emit(sink))return fail();
            if(included&&(!have_peak_||v>peak_level_)){have_peak_=true;peak_level_=v;peak_key_=key;}
            ++rows_;
        }
        if(partial_==end-first){partial_=0;++next_;last_seq_=seq;}return true;
    }
    template<class Sink> bool finish(Sink& sink,bool model_readback_ok){
        if(!active_||!model_readback_ok||next_!=grid_.count||!rows_||!have_peak_)return fail();
        active_=false;CsvLine l;l.text("MODEL_READBACK");l.field(1);l.field(peak_key_);l.signed_field(label_khz(grid_,peak_key_));l.signed_field(int(peak_level_)-80);if(!l.emit(sink))return false;
        l={};l.text("END");l.field(rows_);return l.emit(sink);
    }
private:
    bool fail(){active_=false;return false;}
    Grid grid_{};uint32_t mode_{},next_{},partial_{},rows_{},last_seq_{},part_seq_{},part_tick_{},peak_key_{};uint8_t peak_level_{};bool active_{},have_peak_{};
};
class CsvDecoder {
public:
    explicit CsvDecoder(SavedTrace& dst):dst_(dst){}
    void restart(uint32_t lo=0,uint32_t hi=0){dst_.valid=false;dst_.clear_levels();want_lo_=lo;want_hi_=hi;phase_=len_=mode_=index_=bin_=rows_=last_seq_=tile_seq_=tile_tick_=peak_key_=included_rows_=0;peak_level_=0;failed_=(lo||hi)&&!valid_view(lo,hi);have_peak_=false;emitted_=nullptr;capacity_=emitted_count_=0;diag_={};}
    const Channel& config()const{return config_;}const CsvDiag& diagnostic()const{return diag_;}
    uint32_t included_rows()const{return included_rows_;}unsigned emitted()const{return emitted_count_;}
    bool feed(const char* p,unsigned n,uint8_t* out=nullptr,unsigned cap=0){
        if(!p&&n)return fail();
        emitted_=out;capacity_=cap;emitted_count_=0;
        for(unsigned i=0;i<n;++i){if(failed_||phase_==6)return fail();const char ch=p[i];
            if(ch=='\n'){if(len_&&line_[len_-1]=='\r')--len_;line_[len_]=0;if(!line())return fail();len_=0;}
            else {if(len_>=sizeof(line_)-1||((unsigned char)ch<32&&ch!='\r'))return fail();line_[len_++]=ch;}}
        return true;
    }
    bool finish(){dst_.valid=!failed_&&phase_==6&&!len_&&rows_&&included_rows_;return dst_.valid;}
private:
    bool fail(){failed_=true;dst_.valid=false;return false;}
    bool line(){
        if(!len_)return false;
        if(phase_==0){if(!equal_text(line_,"NEPTUN_SPECTRUM_CSV,8"))return false;++phase_;return true;}
        if(phase_==3){if(!equal_text(line_,csv_columns))return false;++phase_;return true;}
        char* p[14];unsigned n=1;p[0]=line_;
        for(unsigned i=0;i<len_;++i){if(line_[i]=='\r')return false;if(line_[i]==','){if(n==14)return false;line_[i]=0;p[n++]=line_+i+1;}}
        if(phase_==1){
            if(n!=14||!equal_text(p[0],"GEOMETRY"))return false;
            uint32_t v[13];for(unsigned i=0;i<13;++i)if(!parse_u32(p[i+1],v[i]))return false;
            config_.start_khz=v[0];config_.stop_khz=v[1];config_.step_khz=v[5];for(unsigned i=6;i<12;++i)if(v[i]>255)return false;
            config_.lna=uint8_t(v[6]);config_.vga=uint8_t(v[7]);config_.amp=uint8_t(v[8]);config_.hann=uint8_t(v[9]);config_.average=uint8_t(v[10]);config_.depth=uint8_t(v[11]);
            config_.fft_shift=v[3]==256?0:v[3]==512?1:v[3]==1024?2:v[3]==2048?3:4;
            Grid g;mode_=v[12];if(!csv_grid(g,config_,v[2],mode_)||g.width!=v[4]||!dst_.configure(g,want_hi_?want_lo_:g.lo,want_hi_?want_hi_:g.hi)||!g.tile(0,tile_))return false;
            bin_=mode_?tile_.first:0;++phase_;return true;
        }
        if(phase_==2){
            if(n!=13||!equal_text(p[0],"DIAG"))return false;
            uint32_t v[12]{};int32_t input,dbfs,estimate;
            for(unsigned i=0;i<12;++i)if(i!=5&&i!=8&&i!=11&&!parse_u32(p[i+1],v[i]))return false;
            if(v[0]>1||v[3]>1||v[6]>1||v[9]>2||v[10]>1||!parse_s32(p[6],input)||input< -120||input> -20||!parse_s32(p[9],dbfs)||dbfs< -80||dbfs>0||!parse_s32(p[12],estimate))return false;
            diag_.d={{v[4],int16_t(input),v[3]!=0},v[1],v[2],v[7],int16_t(dbfs),v[0]!=0,v[6]!=0};diag_.cal_count=uint8_t(v[9]);diag_.estimate_valid=v[10]!=0;diag_.estimate_dbm10=estimate;
            if(!valid_diag(diag_,config_,dst_.grid))return false;
            ++phase_;return true;
        }
        if(phase_==4&&index_==dst_.grid.count){
            uint32_t model,key;int32_t khz,db;
            if(n!=5||!equal_text(p[0],"MODEL_READBACK")||!parse_u32(p[1],model)||model!=1||!parse_u32(p[2],key)||!have_peak_||key!=peak_key_||!parse_s32(p[3],khz)||khz!=label_khz(dst_.grid,key)||!parse_s32(p[4],db)||db!=int(peak_level_)-80)return false;
            ++phase_;return true;
        }
        if(phase_==5){uint32_t rows;if(n!=2||!equal_text(p[0],"END")||!parse_u32(p[1],rows)||rows!=rows_||!rows)return false;++phase_;return true;}
        if(phase_!=4||n!=8||index_>=dst_.grid.count)return false;
        uint32_t index,bin,included,seq,tick;int32_t khz,db;
        if(!parse_u32(p[0],index)||index!=index_||!parse_u32(p[1],bin)||bin!=bin_||!parse_s32(p[2],khz)||khz!=dst_.grid.label_khz(tile_.center2,bin)||!parse_s32(p[3],db)||db< -80||db>0||!parse_u32(p[4],included)||included!=unsigned(bin>=tile_.first&&bin<tile_.end)||!parse_u32(p[5],seq)||!seq||!parse_u32(p[6],tick)||!equal_text(p[7],db==-80?"FLOOR":db==0?"CEILING":"NONE"))return false;
        if(bin==(mode_?tile_.first:0)){if(last_seq_&&(last_seq_==UINT32_MAX||seq!=last_seq_+1u))return false;tile_seq_=seq;tile_tick_=tick;}
        else if(seq!=tile_seq_||tick!=tile_tick_)return false;
        if(included){const uint8_t level=uint8_t(db+80);const auto key=Grid::key(index,bin);
            if(emitted_){if(emitted_count_>=capacity_)return false;emitted_[emitted_count_++]=level;}
            dst_.add_validated(key,tile_.center2,level);
            if(!have_peak_||level>peak_level_){have_peak_=true;peak_level_=level;peak_key_=key;}++included_rows_;
        }else if(mode_)return false;
        ++rows_;if(++bin_==(mode_?tile_.end:dst_.grid.fft)){last_seq_=tile_seq_;++index_;if(index_<dst_.grid.count){if(!dst_.grid.tile(index_,tile_))return false;bin_=mode_?tile_.first:0;}}
        return true;
    }
    SavedTrace& dst_;Channel config_{};CsvDiag diag_{};Tile tile_{};uint32_t want_lo_{},want_hi_{},phase_{},len_{},mode_{},index_{},bin_{},rows_{},last_seq_{},tile_seq_{},tile_tick_{},peak_key_{},included_rows_{};uint8_t peak_level_{};bool failed_{},have_peak_{};uint8_t* emitted_{};unsigned capacity_{},emitted_count_{};char line_[192]{};
};
}
