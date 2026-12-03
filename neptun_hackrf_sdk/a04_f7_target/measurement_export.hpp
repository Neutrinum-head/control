// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
namespace neptun_export {
struct Line {
    char data[96];unsigned len{0};bool ok{true};
    void ch(char c){if(len<sizeof data)data[len++]=c;else ok=false;}
    void str(const char* s){while(*s)ch(*s++);}
    void u32(uint32_t v){
        char digits[10];unsigned n=0;
        do{digits[n++]=char('0'+v%10u);v/=10u;}while(v);
        while(n)ch(digits[--n]);
    }
    void s64(int64_t v){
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
bool kv(Sink& sink,const char* key,int64_t v){Line l;l.str(key);l.ch(',');l.s64(v);l.end();return l.ok&&sink(l.data,l.len);}
template<class Sink>
bool literal(Sink& sink,const char* s){unsigned n=0;while(s[n])++n;return sink(s,n);}
template<class Sink>
bool encode(Sink& sink,const neptun_config::Channel& c,const neptun_spectrum::Frame& f,const uint8_t* bins){
    if(!neptun_config::valid(c)||!f.seq)return false;
    if(!bins)return false;
    const unsigned n=neptun_config::fft_size(c);
    for(unsigned i=0;i<n;++i)if(bins[i]>80)return false;
    if(!literal(sink,"NEPTUN_SPECTRUM_CSV,3\r\nbuild,A04-F7-DEV\r\nunits,dBFS_UNCAL\r\ncoverage,NOMINAL_UNQUALIFIED\r\nreduction,NONE_FULL_BINS\r\nfilter,AUTO_PRALINE\r\n")||
       !kv(sink,"frame",f.seq)||!kv(sink,"m4_tick",f.tick)||!kv(sink,"start_hz",int64_t(c.start_khz)*1000)||
       !kv(sink,"stop_hz",int64_t(c.stop_khz)*1000)||!kv(sink,"center_hz",neptun_config::center(c))||
       !kv(sink,"sample_rate_hz",20000000u)||!kv(sink,"fft_size",n)||
       !kv(sink,"fft_bin_millihz",78125000u>>c.fft_shift)||!kv(sink,"enbw_millihz",neptun_config::enbw_millihz(c))||
       !kv(sink,"window_code",c.hann)||!kv(sink,"average_blocks",c.average)||!kv(sink,"lna_db",c.lna)||
       !kv(sink,"vga_db",c.vga)||!kv(sink,"rf_amp",c.amp)||!kv(sink,"scale_depth_db",c.depth)||!kv(sink,"preconfigure_delay_ms",0)||
       !literal(sink,"bin,nominal_hz,dbfs,in_requested,limit\r\n"))return false;
    for(unsigned i=0;i<n;++i){
        Line l;l.u32(i);l.ch(',');l.s64(neptun_config::bin_hz(c,i));l.ch(',');
        l.power(bins[i]);l.ch(',');l.u32(neptun_config::bin_included(c,i)?1:0);l.ch(',');
        l.str(bins[i]==0?"FLOOR":bins[i]==80?"CEILING":"NONE");l.end();
        if(!l.ok||!sink(l.data,l.len))return false;
    }
    return kv(sink,"END",n);
}
}
