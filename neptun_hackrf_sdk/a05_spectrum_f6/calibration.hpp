// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
namespace neptun_cal {
struct Reference {
    uint32_t khz;
    int16_t input_dbm;
    bool enabled;
    __attribute__((noipa)) Reference(){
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
    bool model_ok{false},peak_valid{false};uint8_t dsp_shift{0};
};
inline int64_t residual(const Diagnostic& d){return d.peak_hz-int64_t(d.ref.khz)*1000;}
enum class RefError:uint8_t {None,Config,Frame,Rate,Low,High,Frequency};
__attribute__((noipa)) inline RefError reference_error(const neptun_config::Channel& c,const Diagnostic& d){
    if(!neptun_config::valid(c)||!d.ref.enabled||!valid(d.ref,c))return RefError::Config;
    if(!d.model_ok||!d.peak_valid||!d.seq)return RefError::Frame;
    if((d.dsp_shift&&!neptun_config::valid_hybrid(c,d.dsp_shift))||d.rate!=neptun_config::physical_rate(c,d.dsp_shift))return RefError::Rate;
    if(d.dbfs<=-80)return RefError::Low;
    if(d.dbfs>=0)return RefError::High;
    const int64_t err=residual(d);
    const int32_t half=int32_t(d.rate>>(9u+c.fft_shift+d.dsp_shift));
    // FLAT TOP's broad quantized maximum can occupy an adjacent bin.
    const int32_t tolerance=(c.hann==2?3*half:half)+501;
    return err>=-tolerance&&err<=tolerance?RefError::None:RefError::Frequency;
}
inline bool near_reference(const neptun_config::Channel& c,const Diagnostic& d){return reference_error(c,d)==RefError::None;}
inline unsigned select_peak(const neptun_config::Channel& c,const Reference& ref,const uint8_t* bins,unsigned n,unsigned s=0){
    unsigned best=n;uint8_t level=0;
    const bool tied=ref.enabled&&valid(ref,c);
    const int32_t target=tied?int32_t((ref.khz-c.start_khz)*1000u):0;
    for(unsigned i=0;i<n;++i){
        const auto v=bins[i];
        if(!v||v<level||(v==level&&!tied)||!neptun_config::measured_bin_included(c,i,s))continue;
        if(v==level){
            const int32_t a=int32_t(neptun_config::measured_bin_hz(c,i,s)-neptun_mk::khz_hz(c.start_khz))-target;
            const int32_t b=int32_t(neptun_config::measured_bin_hz(c,best,s)-neptun_mk::khz_hz(c.start_khz))-target;
            if((a<0?-a:a)>=(b<0?-b:b))continue;
        }
        best=i;level=v;
    }
    return best;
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
    uint8_t count{0},dsp_shift{0};
    void clear(){count=0;dsp_shift=0;}
    __attribute__((noipa)) bool compatible(const neptun_config::Channel& c,const Diagnostic& d)const{
        return count&&neptun_config::same_settings(settings,c)&&
               a.ref_khz==d.ref.khz&&dsp_shift==d.dsp_shift&&near_reference(c,d);
    }
    __attribute__((noipa)) bool add(const neptun_config::Channel& c,const Diagnostic& d){
        if(count>=2||!near_reference(c,d))return false;
        Point p{};
        p.seq=d.seq;p.ref_khz=d.ref.khz;p.bin_hz=d.peak_hz;
        p.raw_dbfs=d.dbfs;p.input_dbm=d.ref.input_dbm;
        if(!count){settings=c;a=p;dsp_shift=d.dsp_shift;count=1;return true;}
        if(!compatible(c,d)||p.seq<=a.seq)return false;
        const int delta=int(p.input_dbm)-int(a.input_dbm);
        const int error=p.correction10()-a.correction10();
        if((delta>-10&&delta<10)||error>20||error< -20)return false;
        b=p;count=2;return true;
    }
    // 0 rejected, 1 inside interval, 2 marked display-only endpoint.
    // Strict callers (including CSV export) cannot extrapolate.
    __attribute__((noipa)) unsigned estimate10(const neptun_config::Channel& c,const Diagnostic& d,int& dbm10,bool edge=false)const{
        if(count!=2||!compatible(c,d))return 0;
        const int lo=a.raw_dbfs<b.raw_dbfs?a.raw_dbfs:b.raw_dbfs;
        const int hi=a.raw_dbfs>b.raw_dbfs?a.raw_dbfs:b.raw_dbfs;
        const int raw=d.dbfs;
        if(raw<lo-int(edge)||raw>hi+int(edge))return 0;
        const int bounded=raw<lo?lo:raw>hi?hi:raw;
        dbm10=10*bounded+(a.correction10()+b.correction10())/2;
        return raw==bounded?1u:2u;
    }
};
inline void format_dbm10(int value,char* line){
    line[4]=value<0?'-':'+';
    const unsigned v=unsigned(value<0?-value:value),q=v/10u;
    line[9]=char('0'+v-q*10u);neptun_mk::fixed_decimal(line+5,3,q);
}
}
