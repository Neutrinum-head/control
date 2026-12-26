// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "channel_config.hpp"
#include "native_consumers.hpp"
namespace neptun_khz {
using neptun_config::Channel;
// F17.6 scalar constructor policy: keep default initialization in code,
// not in an anonymous compiler-generated .rodata aggregate (PPMA placement).
struct Markers {
    uint32_t a_khz,b_khz;int8_t level,level2;uint8_t mode;
    // Session-only screen anchor; legacy NSK1 retains rounded kHz positions.
    uint8_t screen[2];
    __attribute__((noipa)) Markers(){volatile Markers* self=this;self->a_khz=99000;self->b_khz=100000;self->level=-40;self->level2=-60;self->mode=1;self->screen[0]=255;self->screen[1]=255;}
    Markers(uint32_t a,uint32_t b,int8_t l,int8_t l2,uint8_t m):a_khz(a),b_khz(b),level(l),level2(l2),mode(m){screen[0]=255;screen[1]=255;}
};
struct Reference {
    uint32_t khz;int16_t input_dbm;bool enabled;
    __attribute__((noipa)) Reference(){volatile Reference* self=this;self->khz=100000;self->input_dbm=-60;self->enabled=false;}
    Reference(uint32_t f,int16_t dbm,bool on):khz(f),input_dbm(dbm),enabled(on){}
};
static_assert(sizeof(Markers)==16&&sizeof(Reference)==8,"native settings layout");
inline bool valid_ref(const Reference& r,const Channel& c){return r.khz>=c.start_khz&&r.khz<c.stop_khz&&r.input_dbm>=-120&&r.input_dbm<=-20;}
struct Diagnostic {Reference ref{};uint32_t seq{},rate{},peak_key{};int16_t dbfs{};bool model_ok{},peak_valid{};};
struct CalPoint {uint32_t seq{},ref_khz{},key{};int16_t raw_dbfs{},input_dbm{};
    int correction10()const{return 10*(int(input_dbm)-int(raw_dbfs));}};
// Narrow calibration uses the exact FFT bin key. The old tolerance is kept
// in *local* Hz; no absolute 64-bit coordinate and no loss of bin identity.
inline bool residual_hz(const Channel& c,const Diagnostic& d,int32_t& err){
    if(!neptun_config::valid(c)||!valid_ref(d.ref,c)||d.rate!=neptun_config::sample_rate(c))return false;
    Grid g;const auto n=neptun_config::fft_size(c);
    if(!g.configure(c.start_khz,c.stop_khz,d.rate,n,d.rate)||g.count!=1||!valid_key(g,d.peak_key))return false;
    const unsigned bin=d.peak_key&2047u;
    const int32_t off=int32_t(bin)-int32_t(n/2u);
    const unsigned mag=unsigned(off<0?-off:off);
    const unsigned shift=1u+c.fft_shift+neptun_config::rate_shift(c);
    const int32_t rounded=int32_t((mag*156250u+(1u<<(shift-1u)))>>shift);
    err=(g.center2(0)-int32_t(d.ref.khz*2u))*500+(off<0?-rounded:rounded);
    return true;
}
inline bool near_reference(const Channel& c,const Diagnostic& d){
    if(!d.ref.enabled||!d.model_ok||!d.peak_valid||!d.seq||d.dbfs<=-80||d.dbfs>=0)return false;
    int32_t err;if(!residual_hz(c,d,err))return false;
    const int32_t tolerance=int32_t(neptun_config::sample_rate(c)>>(9u+c.fft_shift))+501;
    return err>=-tolerance&&err<=tolerance;
}
struct Calibration {
    Channel settings{};CalPoint a{},b{};uint8_t count{};
    void clear(){count=0;}
    bool compatible(const Channel& c,const Diagnostic& d)const{
        return count&&neptun_config::same_settings(settings,c)&&a.ref_khz==d.ref.khz&&a.key==d.peak_key;
    }
    bool add(const Channel& c,const Diagnostic& d){
        if(count>=2||!near_reference(c,d))return false;
        const CalPoint p{d.seq,d.ref.khz,d.peak_key,d.dbfs,d.ref.input_dbm};
        if(!count){settings=c;a=p;count=1;return true;}
        if(!compatible(c,d)||p.seq<=a.seq)return false;
        const int delta=int(p.input_dbm)-int(a.input_dbm),error=p.correction10()-a.correction10();
        if((delta>-10&&delta<10)||error>20||error< -20)return false;
        b=p;count=2;return true;
    }
    bool estimate10(const Channel& c,const Diagnostic& d,int& dbm10)const{
        if(count!=2||!near_reference(c,d)||!compatible(c,d))return false;
        const int lo=a.raw_dbfs<b.raw_dbfs?a.raw_dbfs:b.raw_dbfs,hi=a.raw_dbfs>b.raw_dbfs?a.raw_dbfs:b.raw_dbfs;
        if(d.dbfs<lo||d.dbfs>hi)return false;
        dbm10=10*int(d.dbfs)+(a.correction10()+b.correction10())/2;return true;
    }
};
// Single schema, explicit little-endian words, same checksum and two-slot
// generation rule as the qualified application. No old format recognition.
inline void put32(uint8_t* p,uint32_t v){for(unsigned i=0;i<4;++i){p[i]=uint8_t(v);v>>=8;}}
inline uint32_t get32(const uint8_t* p){uint32_t v=0;for(unsigned i=0;i<4;++i)v|=uint32_t(p[i])<<(8u*i);return v;}
inline uint32_t checksum(const uint8_t* p,unsigned n){uint32_t h=2166136261u;for(unsigned i=0;i<n;++i)h=(h^p[i])*16777619u;return h;}
inline bool newer_generation(uint32_t a,uint32_t b){const auto d=a-b;return d&&d<0x80000000u;}
inline void write_channel(uint8_t* p,const Channel& c){put32(p,c.start_khz);put32(p+4,c.stop_khz);put32(p+8,c.step_khz);neptun_config::write_controls(p+12,c);}
inline bool read_channel(Channel& c,const uint8_t* p){c.start_khz=get32(p);c.stop_khz=get32(p+4);c.step_khz=get32(p+8);neptun_config::read_controls(c,p+12);return neptun_config::valid_request(c);}
inline bool settings_valid(const Channel& c,const Reference& r,const Markers& m){
    return neptun_config::valid_request(c)&&r.khz<=max_khz&&r.input_dbm>=-120&&r.input_dbm<=-20&&(!r.enabled||(!neptun_config::wide(c)&&valid_ref(r,c)))&&
      m.a_khz<=max_khz&&m.b_khz<=max_khz&&m.mode<=31&&m.level>=-80&&m.level<=0&&m.level2>=-80&&m.level2<=0;
}
struct SettingsRecord {static constexpr unsigned size=48;uint8_t bytes[size];};
struct CalibrationRecord {static constexpr unsigned size=52;uint8_t bytes[size];};
inline bool encode_settings(SettingsRecord& r,uint32_t gen,const Channel& c,const Reference& ref,const Markers& m){
    if(!settings_valid(c,ref,m))return false;
    auto p=r.bytes;p[0]='N';p[1]='S';p[2]='K';p[3]='1';put32(p+4,gen);write_channel(p+8,c);
    p[27]=m.mode;p[28]=uint8_t(int(m.level)+80);p[29]=uint8_t(int(m.level2)+80);p[30]=ref.enabled?1:0;p[31]=uint8_t(int(ref.input_dbm)+120);
    put32(p+32,ref.khz);put32(p+36,m.a_khz);put32(p+40,m.b_khz);put32(p+44,checksum(p,44));return true;
}
inline bool decode_settings(const SettingsRecord& r,Channel& c,Reference& ref,Markers& m){
    const auto p=r.bytes;
    if(p[0]!='N'||p[1]!='S'||p[2]!='K'||p[3]!='1'||p[27]>31||p[28]>80||p[29]>80||p[30]>1||p[31]>100||get32(p+44)!=checksum(p,44))return false;
    Channel ch;Reference rr;Markers mm;if(!read_channel(ch,p+8))return false;
    mm.mode=p[27];mm.level=int8_t(int(p[28])-80);mm.level2=int8_t(int(p[29])-80);rr.enabled=p[30]!=0;rr.input_dbm=int16_t(int(p[31])-120);rr.khz=get32(p+32);mm.a_khz=get32(p+36);mm.b_khz=get32(p+40);
    if(!settings_valid(ch,rr,mm))return false;
    c=ch;ref=rr;m=mm;return true;
}
inline bool same_payload(const SettingsRecord& a,const SettingsRecord& b){for(unsigned i=0;i<44;++i)if((i<4||i>=8)&&a.bytes[i]!=b.bytes[i])return false;return true;}
inline Diagnostic point_diag(const Calibration& c,const CalPoint& p){Diagnostic d;d.ref={p.ref_khz,p.input_dbm,true};d.seq=p.seq;d.rate=neptun_config::sample_rate(c.settings);d.peak_key=p.key;d.dbfs=p.raw_dbfs;d.model_ok=d.peak_valid=true;return d;}
inline bool encode_calibration(CalibrationRecord& r,uint32_t gen,const Calibration& c){
    if(c.count!=0&&c.count!=2)return false;
    if(c.count){Calibration verify;if(!verify.add(c.settings,point_diag(c,c.a))||!verify.add(c.settings,point_diag(c,c.b)))return false;}
    auto p=r.bytes;for(unsigned i=0;i<r.size;++i)p[i]=0;
    p[0]='N';p[1]='C';p[2]='K';p[3]='1';put32(p+4,gen);p[27]=c.count;
    if(c.count){write_channel(p+8,c.settings);put32(p+28,c.a.ref_khz);put32(p+32,c.a.key);put32(p+36,c.a.seq);put32(p+40,c.b.seq);
        p[44]=uint8_t(int(c.a.raw_dbfs)+80);p[45]=uint8_t(int(c.b.raw_dbfs)+80);p[46]=uint8_t(int(c.a.input_dbm)+120);p[47]=uint8_t(int(c.b.input_dbm)+120);}
    put32(p+48,checksum(p,48));return true;
}
inline bool decode_calibration(const CalibrationRecord& r,Calibration& c){
    const auto p=r.bytes;if(p[0]!='N'||p[1]!='C'||p[2]!='K'||p[3]!='1'||get32(p+48)!=checksum(p,48)||(p[27]!=0&&p[27]!=2))return false;
    Calibration next;
    if(p[27]){Channel ch;if(!read_channel(ch,p+8)||p[44]>80||p[45]>80||p[46]>100||p[47]>100)return false;
        for(unsigned i=0;i<2;++i){Diagnostic d;d.ref={get32(p+28),int16_t(int(p[46+i])-120),true};d.seq=get32(p+36+4*i);d.rate=neptun_config::sample_rate(ch);d.peak_key=get32(p+32);d.dbfs=int16_t(int(p[44+i])-80);d.model_ok=d.peak_valid=true;
            if(!next.add(ch,d))return false;}
    }else for(unsigned i=8;i<48;++i)if(p[i])return false;
    c=next;return true;
}
}
