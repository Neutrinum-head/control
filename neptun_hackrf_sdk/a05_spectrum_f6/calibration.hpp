// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
namespace neptun_cal {
struct Reference {
    uint32_t khz;
    int16_t input_dbm;
    bool enabled;
    __attribute__((always_inline)) Reference(){
        volatile Reference* self=this;
        self->khz=100000;self->input_dbm=-60;self->enabled=false;
    }
};
inline bool same(const Reference& a,const Reference& b){
    return a.khz==b.khz&&a.input_dbm==b.input_dbm&&a.enabled==b.enabled;
}
inline bool valid(const Reference& r,const neptun_config::Channel& c){
    return r.khz>=c.start_khz&&r.khz<c.stop_khz&&r.input_dbm>=-120&&r.input_dbm<=-20;
}
struct Diagnostic {
    Reference ref{};
    uint32_t seq{0},rate{0};
    int64_t peak_hz{0};
    int16_t dbfs{0};
    bool model_ok{false},peak_valid{false};
};
inline int64_t residual(const Diagnostic& d){return d.peak_hz-int64_t(d.ref.khz)*1000;}
__attribute__((noipa)) inline bool near_reference(const neptun_config::Channel& c,const Diagnostic& d){
    if(!neptun_config::valid(c)||!d.ref.enabled||!valid(d.ref,c)||!d.model_ok||!d.peak_valid||!d.seq||
       d.rate!=neptun_config::sample_rate(c)||d.dbfs<=-80||d.dbfs>=0)return false;
    const int64_t err=residual(d);
    const int32_t tolerance=int32_t(neptun_config::sample_rate(c)>>(9u+c.fft_shift))+501;
    return err>=-tolerance&&err<=tolerance;
}
struct Point {
    uint32_t seq{0},ref_khz{0};
    int64_t bin_hz{0};
    int16_t raw_dbfs{0},input_dbm{0};
    int correction10() const{return 10*(int(input_dbm)-int(raw_dbfs));}
};
struct Calibration {
    neptun_config::Channel settings{};
    Point a{},b{};
    uint8_t count{0};
    void clear(){count=0;}
    __attribute__((noipa)) bool compatible(const neptun_config::Channel& c,const Diagnostic& d)const{
        return count&&neptun_config::same_settings(settings,c)&&
               a.ref_khz==d.ref.khz&&a.bin_hz==d.peak_hz;
    }
    __attribute__((noipa)) bool add(const neptun_config::Channel& c,const Diagnostic& d){
        if(count>=2||!near_reference(c,d))return false;
        Point p{};
        p.seq=d.seq;p.ref_khz=d.ref.khz;p.bin_hz=d.peak_hz;
        p.raw_dbfs=d.dbfs;p.input_dbm=d.ref.input_dbm;
        if(!count){settings=c;a=p;count=1;return true;}
        if(!compatible(c,d)||p.seq<=a.seq)return false;
        const int delta=int(p.input_dbm)-int(a.input_dbm);
        const int error=p.correction10()-a.correction10();
        if((delta>-10&&delta<10)||error>20||error< -20)return false;
        b=p;count=2;return true;
    }
    __attribute__((noipa)) bool estimate10(const neptun_config::Channel& c,const Diagnostic& d,int& dbm10)const{
        if(count!=2||!near_reference(c,d)||!compatible(c,d))return false;
        const int lo=a.raw_dbfs<b.raw_dbfs?a.raw_dbfs:b.raw_dbfs;
        const int hi=a.raw_dbfs>b.raw_dbfs?a.raw_dbfs:b.raw_dbfs;
        if(d.dbfs<lo||d.dbfs>hi)return false;
        dbm10=10*int(d.dbfs)+(a.correction10()+b.correction10())/2;return true;
    }
};
inline void format_dbm10(int value,char* line){
    line[4]=value<0?'-':'+';
    unsigned v=unsigned(value<0?-value:value);
    line[9]=char('0'+v%10u);v/=10;
    for(int i=7;i>=5;--i){line[i]=char('0'+v%10u);v/=10;}
}
}
