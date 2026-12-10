// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_a05 {
// Explicit byte layout, independent of target struct padding. Two slots on SD.
struct CalibrationRecord {static constexpr unsigned size=96; uint8_t bytes[size];};
inline uint32_t calibration_checksum(const CalibrationRecord& r){
    return record_checksum(r.bytes,92);
}
__attribute__((noipa)) inline bool encode_calibration(CalibrationRecord& r,uint32_t gen,const neptun_cal::Calibration& c){
    if(c.count!=0&&c.count!=2)return false;
    auto* p=r.bytes;for(unsigned i=0;i<r.size;++i)p[i]=0;
    p[0]='N';p[1]='C';p[2]='A';p[3]=c.count&&c.dsp_shift?'2':'1';put32(p+4,gen);p[84]=c.count;
    if(c.count){
        SettingsRecord s;neptun_cal::Reference ref;Markers m;
        ref.khz=c.a.ref_khz;ref.input_dbm=c.a.input_dbm;ref.enabled=true;
        if(!encode_settings(s,gen,c.settings,ref,m))return false;
        for(unsigned i=0;i<s.size;++i)p[8+i]=s.bytes[i];
        put32(p+64,c.a.seq);put32(p+68,c.b.seq);put64(p+72,uint64_t(c.a.bin_hz));
        p[80]=uint8_t(c.a.raw_dbfs+80);p[81]=uint8_t(c.b.raw_dbfs+80);
        p[82]=uint8_t(c.a.input_dbm+120);p[83]=uint8_t(c.b.input_dbm+120);
        if(c.dsp_shift){if(!neptun_config::valid_hybrid(c.settings,c.dsp_shift))return false;p[85]=c.dsp_shift;put32(p+86,uint32_t(int32_t(c.b.bin_hz-c.a.bin_hz)));}
    }
    put32(p+92,calibration_checksum(r));return true;
}
__attribute__((noipa)) inline bool decode_calibration(const CalibrationRecord& r,neptun_cal::Calibration& c){
    const auto* p=r.bytes;
    if(p[0]!='N'||p[1]!='C'||p[2]!='A'||(p[3]!='1'&&p[3]!='2')||get32(p+92)!=calibration_checksum(r)||(p[84]!=0&&p[84]!=2))return false;
    const bool hybrid=p[3]=='2';
    if(hybrid&&(!p[84]||!p[85]||p[85]>9))return false;
    for(unsigned i=hybrid?90u:85u;i<92;++i)if(p[i])return false;
    neptun_cal::Calibration next;
    if(p[84]){
        SettingsRecord s;for(unsigned i=0;i<s.size;++i)s.bytes[i]=p[8+i];
        neptun_config::Channel ch;neptun_cal::Reference ref;Markers m;
        if(!decode_settings(s,ch,ref,m)||!ref.enabled||p[80]>80||p[81]>80||p[82]>100||p[83]>100||ref.input_dbm!=int(p[82])-120)return false;
        const auto hz=get64(p+72);if(hz>uint64_t(neptun_config::max_khz)*1000u)return false;
        for(unsigned i=0;i<2;++i){
            neptun_cal::Diagnostic d;d.ref=ref;d.ref.input_dbm=int(p[82+i])-120;
            d.seq=get32(p+64+4*i);d.dsp_shift=p[85];d.rate=neptun_config::physical_rate(ch,d.dsp_shift);d.peak_hz=int64_t(hz)+(hybrid&&i?int32_t(get32(p+86)):0);
            d.dbfs=int(p[80+i])-80;d.model_ok=d.peak_valid=true;
            if(!next.add(ch,d))return false;
        }
    }else for(unsigned i=8;i<84;++i)if(p[i])return false;
    c=next;return true;
}
}
