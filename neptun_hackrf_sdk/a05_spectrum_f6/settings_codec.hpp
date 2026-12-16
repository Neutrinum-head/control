// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_a05 {
// Exact SD filenames, constructed on caller stack. Only the slot digit
// differs. Keep current/legacy read fallback and never alias path buffers.
__attribute__((noipa)) inline void make_record_path(char16_t* out,unsigned slot,unsigned kind){
    const char16_t* src=kind==1?u"/NEPTUN/NSCAL0.CFG":kind==2?u"/NEPTUN/NSPECTR0.CFG":u"/NEPTUN/NSP6_0.CFG";
    const unsigned length=kind==2?21u:19u;
    __builtin_memcpy(out,src,length*sizeof(char16_t));
    out[length-6u]=slot?u'1':u'0';
}
struct SettingsRecord {
    static constexpr unsigned size=56;
    uint8_t bytes[size];
};
#if defined(NEPTUN_F10E_COPY_CODEC) && defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
static_assert(sizeof(uint32_t)==4&&sizeof(uint64_t)==8,"SD wire widths");
__attribute__((noipa)) inline void put32(uint8_t* p,uint32_t v){__builtin_memcpy(p,&v,4);}
__attribute__((noipa)) inline uint32_t get32(const uint8_t* p){uint32_t v;__builtin_memcpy(&v,p,4);return v;}
__attribute__((noipa)) inline void put64(uint8_t* p,uint64_t v){__builtin_memcpy(p,&v,8);}
__attribute__((noipa)) inline uint64_t get64(const uint8_t* p){uint64_t v;__builtin_memcpy(&v,p,8);return v;}
#else
__attribute__((noipa)) inline void put32(uint8_t* p,uint32_t v){for(unsigned i=0;i<4;++i){p[i]=uint8_t(v);v>>=8;}}
__attribute__((noipa)) inline uint32_t get32(const uint8_t* p){uint32_t v=0;for(unsigned i=0;i<4;++i)v|=uint32_t(p[i])<<(8u*i);return v;}
__attribute__((noipa)) inline void put64(uint8_t* p,uint64_t v){put32(p,uint32_t(v));put32(p+4,uint32_t(v>>32));}
__attribute__((noipa)) inline uint64_t get64(const uint8_t* p){return uint64_t(get32(p))|(uint64_t(get32(p+4))<<32);}
#endif
__attribute__((noipa)) inline uint32_t record_checksum(const uint8_t* bytes,unsigned size){
    uint32_t h=2166136261u;
    for(unsigned i=0;i<size;++i){h^=bytes[i];h*=16777619u;}
    return h;
}
inline uint32_t settings_checksum(const SettingsRecord& r){
    return record_checksum(r.bytes,52);
}
__attribute__((noipa)) inline bool settings_valid(const neptun_config::Channel& c,const neptun_cal::Reference& ref,const Markers& m){
    constexpr int64_t max_hz=int64_t(neptun_config::max_khz)*1000;
    return neptun_config::valid_request(c)&&ref.khz<=neptun_config::max_khz&&ref.input_dbm>=-120&&ref.input_dbm<=-20&&
        (!ref.enabled||(!neptun_config::wide(c)&&neptun_cal::valid(ref,c)))&&
        m.mode<=31&&m.level>=-80&&m.level<=0&&m.level2>=-80&&m.level2<=0&&m.a_hz>=0&&m.a_hz<=max_hz&&m.b_hz>=0&&m.b_hz<=max_hz;
}
__attribute__((noipa)) inline bool encode_settings(SettingsRecord& r,uint32_t gen,const neptun_config::Channel& c,const neptun_cal::Reference& ref,const Markers& m){
    if(!settings_valid(c,ref,m))return false;
    auto* p=r.bytes;
    p[0]='N';p[1]='S';p[2]='P';p[3]='2';
    put32(p+4,gen);put32(p+8,c.start_khz);put32(p+12,c.stop_khz);put32(p+16,c.step_khz);
    neptun_config::write_controls(p+20,c);
    p[27]=m.mode;p[28]=uint8_t(int(m.level)+80);p[29]=ref.enabled?1:0;p[30]=uint8_t(int(ref.input_dbm)+120);p[31]=uint8_t(int(m.level2)+80);
    put32(p+32,ref.khz);put64(p+36,uint64_t(m.a_hz));put64(p+44,uint64_t(m.b_hz));
    put32(p+52,settings_checksum(r));return true;
}
__attribute__((noipa)) inline bool decode_settings(const SettingsRecord& r,neptun_config::Channel& c,neptun_cal::Reference& ref,Markers& m){
    const auto* p=r.bytes;
    const bool legacy=p[3]=='1';
    if(p[0]!='N'||p[1]!='S'||p[2]!='P'||(!legacy&&p[3]!='2')||(legacy?(p[31]||p[27]>3):p[31]>80)||p[28]>80||p[29]>1||p[30]>100||
        get32(p+52)!=settings_checksum(r))return false;
    neptun_config::Channel next;neptun_cal::Reference next_ref;Markers next_m;
    next.start_khz=get32(p+8);next.stop_khz=get32(p+12);next.step_khz=get32(p+16);
    neptun_config::read_controls(next,p+20);
    next_m.mode=legacy?(p[27]==0?1:p[27]==1?2:p[27]==2?6:9):p[27];next_m.level2=legacy?-60:int8_t(int(p[31])-80);next_m.level=int8_t(int(p[28])-80);next_ref.enabled=p[29]!=0;next_ref.input_dbm=int16_t(int(p[30])-120);
    next_ref.khz=get32(p+32);
    const auto a=get64(p+36),b=get64(p+44);
    constexpr uint64_t max_hz=uint64_t(neptun_config::max_khz)*1000u;
    if(a>max_hz||b>max_hz)return false;
    next_m.a_hz=int64_t(a);next_m.b_hz=int64_t(b);
    if(!settings_valid(next,next_ref,next_m))return false;
    c=next;ref=next_ref;m=next_m;return true;
}
inline bool same_payload(const SettingsRecord& a,const SettingsRecord& b){
    if(a.bytes[3]!=b.bytes[3])return false;
    for(unsigned i=8;i<52;++i)if(a.bytes[i]!=b.bytes[i])return false;
    return true;
}
// Serial comparison remains valid across a single uint32 wrap.
inline bool newer_generation(uint32_t a,uint32_t b){const uint32_t d=a-b;return d&&d<0x80000000u;}
}
