// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
#include "calibration.hpp"
namespace previous_export {
struct Line {
    char data[96];unsigned len{0};bool ok{true};
    void ch(char c){if(len<sizeof data)data[len++]=c;else ok=false;}
    __attribute__((noipa)) void str(const char* s){while(*s)ch(*s++);}
    __attribute__((noipa)) void u32(uint32_t v){
        char digits[10];unsigned n=0;
        do{digits[n++]=char('0'+v%10u);v/=10u;}while(v);
        while(n)ch(digits[--n]);
    }
    __attribute__((noipa)) void s64(int64_t v){
        if(v<0){ch('-');v=-v;}
        // Bounded RF domain <=7.11GHz, decimal shift/add avoids 64-bit divide.
        uint8_t digits[10]{};
        for(int bit=33;bit>=0;--bit){
            unsigned carry=unsigned((uint64_t(v)>>bit)&1u);
            for(int j=9;j>=0;--j){
                unsigned n=digits[j]*2u+carry;
                carry=n>=10u?1u:0u;digits[j]=uint8_t(n-carry*10u);
            }
        }
        unsigned i=0;while(i<9&&digits[i]==0)++i;
        for(;i<10;++i)ch(char('0'+digits[i]));
    }
    void power(uint8_t v){if(v<80)ch('-');u32(80u-v);}
    void end(){ch('\r');ch('\n');}
};
template<class Sink>
__attribute__((noipa)) bool kv(Sink& sink,const char* key,int64_t v){Line l;l.str(key);l.ch(',');l.s64(v);l.end();return l.ok&&sink(l.data,l.len);}
template<class Sink>
__attribute__((noipa)) bool literal(Sink& sink,const char* s){unsigned n=0;while(s[n])++n;return sink(s,n);}
template<class Sink>
__attribute__((noipa)) bool write_bin_line(Sink& sink,Line& l,uint8_t value){
    l.str(value==0?"FLOOR":value==80?"CEILING":"NONE");l.end();
    return l.ok&&sink(l.data,l.len);
}
// Shared acquisition metadata; identical key/value encoding for both paths.
template<class Sink>
__attribute__((noipa)) bool acquisition(Sink& sink,const neptun_config::Channel& c){
    static const char keys[8][18]={
        "fft_size","fft_bin_millihz","enbw_millihz","window_code","average_blocks","lna_db","vga_db","rf_amp"
    };
    const uint32_t values[]={neptun_config::fft_size(c),neptun_config::bin_millihz(c),
        neptun_config::enbw_millihz(c),c.hann,c.average,c.lna,c.vga,c.amp};
    for(unsigned i=0;i<8;++i)if(!kv(sink,keys[i],values[i]))return false;
    return true;
}
template<class Sink>
__attribute__((noipa)) bool encode(Sink& sink,const neptun_config::Channel& c,const neptun_spectrum::Frame& f,const uint8_t* bins,const neptun_cal::Diagnostic* diag=nullptr,const neptun_cal::Calibration* cal=nullptr){
    if(!neptun_config::valid(c)||!f.seq)return false;
    if(!bins)return false;
    const unsigned n=neptun_config::fft_size(c);
    for(unsigned i=0;i<n;++i)if(bins[i]>80)return false;
    if(!literal(sink,"NEPTUN_SPECTRUM_CSV,5\r\nbuild,NEPTUN-A05-F5-F6-DEV\r\nunits,dBFS_UNCAL\r\ncoverage,NOMINAL_UNQUALIFIED\r\nreduction,NONE_FULL_BINS\r\nfilter,AUTO_PRALINE\r\n")||
       !kv(sink,"frame",f.seq)||!kv(sink,"m4_tick",f.tick)||!kv(sink,"start_hz",int64_t(c.start_khz)*1000)||
       !kv(sink,"stop_hz",int64_t(c.stop_khz)*1000)||!kv(sink,"center_hz",neptun_config::center(c))||
       !kv(sink,"sample_rate_hz",neptun_config::sample_rate(c))||!acquisition(sink,c)||
       !kv(sink,"scale_depth_db",c.depth)||!kv(sink,"preconfigure_delay_ms",0))return false;
    if(diag){
        if(!kv(sink,"model_readback_ok",diag->model_ok)||!kv(sink,"model_rate_hz",diag->rate)||
           !literal(sink,"tune_api_status,UNAVAILABLE\r\nphysical_lo,UNVERIFIED\r\nconverter,OFF\r\nrx_correction_hz,0\r\n")||
           !kv(sink,"ref_enabled",diag->ref.enabled)||!kv(sink,"peak_valid",diag->peak_valid))return false;
        if(diag->peak_valid&&(!kv(sink,"peak_hz",diag->peak_hz)||!kv(sink,"peak_dbfs",diag->dbfs)))return false;
        if(diag->ref.enabled){
            if(!kv(sink,"reference_hz",int64_t(diag->ref.khz)*1000)||!kv(sink,"reference_input_dbm",diag->ref.input_dbm)||
               !kv(sink,"reference_match",neptun_cal::near_reference(c,*diag)))return false;
            if(diag->peak_valid&&!kv(sink,"frequency_residual_hz",neptun_cal::residual(*diag)))return false;
        }
        if(cal&&cal->compatible(c,*diag)){
            if(!kv(sink,"cal_points",cal->count)||!kv(sink,"cal_a_seq",cal->a.seq)||
               !kv(sink,"cal_a_input_dbm",cal->a.input_dbm)||!kv(sink,"cal_a_raw_dbfs",cal->a.raw_dbfs))return false;
            if(cal->count==2&&(!kv(sink,"cal_b_seq",cal->b.seq)||!kv(sink,"cal_b_input_dbm",cal->b.input_dbm)||
               !kv(sink,"cal_b_raw_dbfs",cal->b.raw_dbfs)))return false;
        }
        int dbm10=0;
        if(cal&&cal->estimate10(c,*diag,dbm10)){
            if(!kv(sink,"peak_estimate_dbm_x10",dbm10)||!literal(sink,"cal_status,LOCAL_TWO_POINT_ESTIMATE\r\n"))return false;
        }else if(!literal(sink,"cal_status,UNCALIBRATED\r\n"))return false;
    }
    if(!literal(sink,"bin,nominal_hz,dbfs,in_requested,limit\r\n"))return false;
    for(unsigned i=0;i<n;++i){
        Line l;l.u32(i);l.ch(',');l.s64(neptun_config::bin_hz(c,i));l.ch(',');
        l.power(bins[i]);l.ch(',');l.u32(neptun_config::bin_included(c,i)?1:0);l.ch(',');
        if(!write_bin_line(sink,l,bins[i]))return false;
    }
    return kv(sink,"END",n);
}
}
