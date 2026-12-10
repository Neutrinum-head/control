// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
#include "calibration.hpp"
namespace neptun_export {
static constexpr char keys_measurement_0[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.csv.keys_measurement_0")))="fft_size\0fft_bin_millihz\0enbw_millihz\0window_code\0average_blocks\0lna_db\0vga_db\0rf_amp";
static constexpr char keys_measurement_1[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.csv.keys_measurement_1")))="frame\0m4_tick\0start_hz\0stop_hz\0center_hz\0sample_rate_hz";
static constexpr char keys_measurement_2[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.csv.keys_measurement_2")))="model_readback_ok\0model_rate_hz";
static constexpr char keys_measurement_3[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.csv.keys_measurement_3")))="reference_hz\0reference_input_dbm\0reference_match";
static constexpr char keys_measurement_4[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.csv.keys_measurement_4")))="cal_points\0cal_a_seq\0cal_a_input_dbm\0cal_a_raw_dbfs\0cal_b_seq\0cal_b_input_dbm\0cal_b_raw_dbfs";
#if defined(NEPTUN_F10E_PACKED_METADATA)
static constexpr char keys_stream_5[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.csv.keys_stream_5")))="start_hz\0stop_hz\0sample_rate_hz";
#else
static constexpr char keys_stream_5[] __attribute__((section(".rodata.ui.external_app.neptun_ui_lab.csv.keys_stream_5")))="start_hz\0stop_hz\0sample_rate_hz\0tiles";
#endif
#if defined(NEPTUN_F10F_LINE_INLINE)
#define F10F_LINE_ATTR inline
#elif defined(NEPTUN_F10F_LINE_IPA)
#define F10F_LINE_ATTR __attribute__((noinline,noclone))
#else
#define F10F_LINE_ATTR __attribute__((noipa))
#endif
struct Line {
    char data[96];unsigned len{0};bool ok{true};
    F10F_LINE_ATTR void ch(char c){if(len<sizeof data)data[len++]=c;else ok=false;}
    F10F_LINE_ATTR void str(const char* s){while(*s)ch(*s++);}
    __attribute__((noipa)) void u32(uint32_t v){
        char digits[10];unsigned n=0;
        do{const uint32_t q=v/10u;digits[n++]=char('0'+v-q*10u);v=q;}while(v);
        while(n)ch(digits[--n]);
    }
    __attribute__((noipa)) void s64(int64_t v){
        if(v<0){ch('-');v=-v;}
        uint64_t mag=uint64_t(v);
        unsigned billions=0;
        while(mag>=1000000000u){mag-=1000000000u;++billions;}
        if(!billions){u32(uint32_t(mag));return;}
        u32(billions);
        char digits[9];neptun_mk::fixed_decimal(digits,9,uint32_t(mag));
        for(char d:digits)ch(d);
    }
    F10F_LINE_ATTR void power(uint8_t v){if(v<80)ch('-');u32(80u-v);}
    F10F_LINE_ATTR void end(){ch('\r');ch('\n');}
    F10F_LINE_ATTR void field(int64_t v){s64(v);ch(',');}
    F10F_LINE_ATTR void field32(uint32_t v){u32(v);ch(',');}
};
#undef F10F_LINE_ATTR
template<class Sink>
__attribute__((noipa)) bool kv(Sink& sink,const char* key,int64_t v){Line l;l.str(key);l.ch(',');l.s64(v);l.end();return l.ok&&sink(l.data,l.len);}
template<class Sink>
__attribute__((noipa)) bool literal(Sink& sink,const char* s){unsigned n=0;while(s[n])++n;return sink(s,n);}
template<class Sink>
__attribute__((noipa)) bool write_bin_line(Sink& sink,Line& l,uint8_t value){
    l.str(value==0?"FLOOR":value==80?"CEILING":"NONE");l.end();
    return l.ok&&sink(l.data,l.len);
}
#if defined(NEPTUN_F10E_PACKED_METADATA)
// 2-bit kind per word: 0 unsigned, 1 signed, 2 kHz, 3 half-kHz.
// All metadata snapshots fit these exact domains; retain full int64 output.
// One conversion/emit loop, no arrays of redundant high words.
__attribute__((noipa)) inline int64_t metadata_value(uint32_t value,unsigned kind){
    if(kind==0)return value;
    if(kind==1)return int32_t(value);
    const int64_t hz=neptun_mk::khz_hz(value);
    return kind==2?hz:hz/2;
}
#else
#endif
template<class Sink>
#if defined(NEPTUN_F10E_PACKED_METADATA)
__attribute__((noipa)) bool metadata(Sink& sink,const char* keys,const uint32_t* values,unsigned count,unsigned kinds=0){
    for(unsigned i=0;i<count;++i,kinds>>=2){
        if(!kv(sink,keys,metadata_value(values[i],kinds&3u)))return false;
#else
__attribute__((noipa)) bool metadata(Sink& sink,const char* keys,const int64_t* values,unsigned count){
    for(unsigned i=0;i<count;++i){
        if(!kv(sink,keys,values[i]))return false;
#endif
        while(*keys++){}
    }
    return true;
}
#if defined(NEPTUN_F10E_PACKED_METADATA)
// These complete lines appear in both narrow and wide files, in the same
// order. Split only at CRLF boundaries; previous byte contract unchanged.
template<class Sink>
__attribute__((noipa)) bool common_csv(Sink& sink){
    return literal(sink,"units,dBFS_UNCAL\r\ncoverage,NOMINAL_UNQUALIFIED\r\n");
}
template<class Sink>
__attribute__((noipa)) bool build_csv(Sink& sink){
    return literal(sink,"build,NEPTUN-A05-F5-F6-DEV\r\n");
}

#else
#endif
// Shared acquisition metadata; identical key/value encoding for both paths.
template<class Sink>
__attribute__((noipa)) bool acquisition(Sink& sink,const neptun_config::Channel& c,unsigned ds=0){
#if defined(NEPTUN_F10E_PACKED_METADATA)
    const uint32_t values[]={neptun_config::fft_size(c),neptun_config::bin_millihz(c,ds),
#else
    const int64_t values[]={neptun_config::fft_size(c),neptun_config::bin_millihz(c,ds),
#endif
        neptun_config::enbw_millihz(c,ds),c.hann,c.average,c.lna,c.vga,c.amp};
    return metadata(sink,keys_measurement_0,values,8);
}
template<class Sink>
__attribute__((noipa)) bool encode(Sink& sink,const neptun_config::Channel& c,const neptun_spectrum::Frame& f,const uint8_t* bins,const neptun_cal::Diagnostic* diag=nullptr,const neptun_cal::Calibration* cal=nullptr,unsigned start=0,unsigned limit=UINT32_MAX){
    if(!neptun_config::valid(c)||!f.seq)return false;
    if(!bins)return false;
    const unsigned ds=diag?diag->dsp_shift:0;
    if(ds&&(!neptun_config::valid_hybrid(c,ds)||diag->rate!=neptun_config::hybrid_rx_rate))return false;
    const unsigned n=neptun_config::fft_size(c);
    if(start>=n||!limit)return false;
    const unsigned end=start+(limit<n-start?limit:n-start);
    for(unsigned i=0;i<n;++i)if(bins[i]>80)return false;
    if(!start){
#if defined(NEPTUN_F10E_PACKED_METADATA)
    const uint32_t head[]={f.seq,f.tick,c.start_khz,c.stop_khz,
        c.start_khz+c.stop_khz,neptun_config::physical_rate(c,ds)};
    constexpr unsigned kinds=(2u<<4)|(2u<<6)|(3u<<8);
    if(!literal(sink,ds?"NEPTUN_SPECTRUM_CSV,8\r\n":"NEPTUN_SPECTRUM_CSV,5\r\n")||!build_csv(sink)||!common_csv(sink)||
       !literal(sink,"reduction,NONE_FULL_BINS\r\nfilter,AUTO_PRALINE\r\n")||
       !metadata(sink,keys_measurement_1,head,6,kinds)||
#else
    const int64_t head[]={f.seq,f.tick,neptun_mk::khz_hz(c.start_khz),neptun_mk::khz_hz(c.stop_khz),
        neptun_config::center(c),neptun_config::physical_rate(c,ds)};
    if(!literal(sink,ds?"NEPTUN_SPECTRUM_CSV,8\r\n":"NEPTUN_SPECTRUM_CSV,5\r\n")||!literal(sink,"build,NEPTUN-A05-F5-F6-DEV\r\nunits,dBFS_UNCAL\r\ncoverage,NOMINAL_UNQUALIFIED\r\nreduction,NONE_FULL_BINS\r\nfilter,AUTO_PRALINE\r\n")||
       !metadata(sink,keys_measurement_1,head,6)||
#endif
       (ds&&!kv(sink,"dsp_decimation_shift",ds))||!acquisition(sink,c,ds)||!kv(sink,"scale_depth_db",c.depth)||!literal(sink,"preconfigure_delay_ms,0\r\n"))return false;
    if(diag){
#if defined(NEPTUN_F10E_PACKED_METADATA)
        const uint32_t model[]={diag->model_ok,diag->rate};
#else
        const int64_t model[]={diag->model_ok,diag->rate};
#endif
        if(!metadata(sink,keys_measurement_2,model,2)||
           !literal(sink,"tune_api_status,UNAVAILABLE\r\nphysical_lo,UNVERIFIED\r\nconverter,OFF\r\nrx_correction_hz,0\r\n")||
           !kv(sink,"ref_enabled",diag->ref.enabled)||!kv(sink,"peak_valid",diag->peak_valid))return false;
        if(diag->peak_valid&&(!kv(sink,"peak_hz",diag->peak_hz)||!kv(sink,"peak_dbfs",diag->dbfs)))return false;
        if(diag->ref.enabled){
#if defined(NEPTUN_F10E_PACKED_METADATA)
            const uint32_t values[]={diag->ref.khz,uint32_t(int32_t(diag->ref.input_dbm)),neptun_cal::near_reference(c,*diag)};
            if(!metadata(sink,keys_measurement_3,values,3,2u|(1u<<2)))return false;
#else
            const int64_t values[]={neptun_mk::khz_hz(diag->ref.khz),diag->ref.input_dbm,neptun_cal::near_reference(c,*diag)};
            if(!metadata(sink,keys_measurement_3,values,3))return false;
#endif
            if(diag->peak_valid&&!kv(sink,"frequency_residual_hz",neptun_cal::residual(*diag)))return false;
        }
        if(cal&&cal->compatible(c,*diag)){
#if defined(NEPTUN_F10E_PACKED_METADATA)
            const uint32_t values[]={cal->count,cal->a.seq,uint32_t(int32_t(cal->a.input_dbm)),uint32_t(int32_t(cal->a.raw_dbfs)),
                cal->b.seq,uint32_t(int32_t(cal->b.input_dbm)),uint32_t(int32_t(cal->b.raw_dbfs))};
            constexpr unsigned kinds=(1u<<4)|(1u<<6)|(1u<<10)|(1u<<12);
            if(!metadata(sink,keys_measurement_4,values,cal->count==2?7:4,kinds))return false;
#else
            const int64_t values[]={cal->count,cal->a.seq,cal->a.input_dbm,cal->a.raw_dbfs,
                cal->b.seq,cal->b.input_dbm,cal->b.raw_dbfs};
            if(!metadata(sink,keys_measurement_4,values,cal->count==2?7:4))return false;
#endif
        }
        int dbm10=0;
        if(cal&&cal->estimate10(c,*diag,dbm10)){
            if(!kv(sink,"peak_estimate_dbm_x10",dbm10)||!literal(sink,"cal_status,LOCAL_TWO_POINT_ESTIMATE\r\n"))return false;
        }else if(!literal(sink,"cal_status,UNCALIBRATED\r\n"))return false;
    }
    if(!literal(sink,"bin,nominal_hz,dbfs,in_requested,limit\r\n"))return false;
    }
    // One bin offset, center and span reused by both CSV fields.
    const int64_t center_hz=neptun_config::center(c);
    const uint32_t span_hz=(c.stop_khz-c.start_khz)*1000u;
    for(unsigned i=start;i<end;++i){
        int64_t hz;bool included;
        if(ds){
            const int32_t u=neptun_mk::hybrid_offset32(int32_t(i)-int32_t(n/2),neptun_config::step_units16(c.fft_shift,ds));
            const int64_t f=center_hz*2048+u;
            hz=f<0?-((-f+1024)>>11):(f+1024)>>11;
            const int32_t mid=int32_t(span_hz*1024u),rel=mid+u;
            included=rel>=0&&rel<mid*2;
        }else{
            const int32_t offset=neptun_config::bin_offset(c,i);
            const int32_t relative=int32_t(span_hz/2u)+offset;
            hz=center_hz+offset;included=relative>=0&&uint32_t(relative)<span_hz;
        }
        Line l;l.field32(i);l.field(hz);
        l.power(bins[i]);l.ch(',');l.field32(unsigned(included));
        if(!write_bin_line(sink,l,bins[i]))return false;
    }
    return end!=n||kv(sink,"END",n);
}
}
