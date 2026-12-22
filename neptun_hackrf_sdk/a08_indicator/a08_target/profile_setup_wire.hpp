// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// INDICATOR-private setup proposal: only before opening the pinned CORE session.
// Never read or write this record during a pending CORE transaction.
#include "settings_validation.hpp"
#if defined(__ARM_ARCH_6M__)
#include "profile_editor.hpp"
#endif
#include "ipc_shared.hpp"
#include "private_codec.hpp"
#include "band_plan.hpp"
#include <cstring>
#include <type_traits>
namespace neptun_indicator::profile_setup {
namespace c=neptun_indicator::channel;
namespace w=neptun_ipc;
constexpr size_t bytes=256;
constexpr uint8_t ready=0xa6;
static_assert(sizeof(double)==8 && std::numeric_limits<double>::is_iec559,"binary64");
// Each independently loaded PPMA carries only its required setup dialect.
struct Identity {
    uint64_t epoch{};uint32_t index{},count{};bool audio_clock{};band_plan::Config rf{};
#if !defined(NEPTUN_INDICATOR_WIRE_V1)
    // Only measured-plan CAL uses v2; persisted profiles remain v1.
    uint32_t usable_hz{},response_id{};
#endif
};
inline bool valid(const Identity& i){
#if defined(NEPTUN_INDICATOR_WIRE_V1)
    return i.epoch&&i.count&&i.index<i.count&&band_plan::valid(i.rf);
#else
    return i.epoch&&i.count&&i.index<i.count&&band_plan::valid(i.rf)&&
        ((!i.usable_hz&&!i.response_id)||(i.usable_hz&&i.response_id&&
         i.count==1&&!i.index&&!i.rf.average&&i.audio_clock&&
         i.usable_hz<=band_plan::sample_rate(i.rf)));
#endif
}
#if defined(NEPTUN_INDICATOR_WIRE_V1)
inline uint8_t version(const Identity&){return 1;}
#else
inline uint8_t version(const Identity& i){return i.response_id?2:1;}
#endif
using settings_validation::field_offsets;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
static_assert(offsetof(c::Settings,profile_generation)==0 &&
              offsetof(c::Settings,id)==8 && offsetof(c::Settings,range.start)==16 &&
              offsetof(c::Settings,range.stop)==24 && offsetof(c::Settings,max_age_us)==32,
              "exact contiguous 64-bit prefix");
constexpr bool contiguous(unsigned start,unsigned count){
    for(unsigned i=0;i<count;++i)if(field_offsets[start+i]!=field_offsets[start]+8*i)return false;
    return true;
}
static_assert(contiguous(0,10)&&contiguous(10,3)&&contiguous(13,3)&&contiguous(16,5),
              "exact contiguous double groups");
// The source/target byte spans exclude all padding and non-wire fields.
#if !defined(__ARM_ARCH_7EM__) || defined(NEPTUN_A09_M4_COMPACT_SETUP)
struct TransferSpan {uint8_t setting,wire,length;};
static_assert(sizeof(TransferSpan)==3,"compact wire span");
#if defined(__ARM_ARCH_6M__)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.transfer_spans"),used))
#endif
static constexpr TransferSpan transfer_spans[]={
    {0,20,40},{field_offsets[0],64,80},{field_offsets[10],144,24},
    {field_offsets[13],168,24},{field_offsets[16],192,40}
};
static_assert(sizeof transfer_spans==15,"five exact byte spans");
#endif
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline void transfer_fields(uint8_t* dst,const uint8_t* src,bool decode){
#if defined(__ARM_ARCH_7EM__) && !defined(NEPTUN_A09_M4_COMPACT_SETUP)
    if(decode)std::memcpy(dst,src+20,40);else std::memcpy(dst+20,src,40);
    unsigned field=0,offset=64;
    for(unsigned run=0;run<4;++run){
        const unsigned count=run==0?10:run==3?5:3;
        const unsigned n=count*8,setting=field_offsets[field];
        if(decode)std::memcpy(dst+setting,src+offset,n);
        else std::memcpy(dst+offset,src+setting,n);
        field+=count;offset+=n;
    }
#else
    for(const auto& span:transfer_spans)
        std::memcpy(dst+(decode?span.setting:span.wire),
                    src+(decode?span.wire:span.setting),span.length);
#endif
}
#endif
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool match_header(const uint8_t* p,const Identity& id,uint8_t marker,uint8_t type){
    return valid(id)&&p[0]==marker&&p[1]=='N'&&p[2]==type&&p[3]==version(id)&&
        private_codec::get32(p+4)==id.index&&private_codec::get32(p+8)==id.count&&
        private_codec::get64(p+12)==id.epoch&&private_codec::get32(p+252)==private_codec::checksum(p+1,251);
}
inline void put_double(uint8_t* p,double v){
    uint64_t u;std::memcpy(&u,&v,sizeof u);private_codec::put64(p,u);
}
inline double get_double(const uint8_t* p){
    const uint64_t u=private_codec::get64(p);double v;std::memcpy(&v,&u,sizeof v);return v;
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool encode_bytes(uint8_t* p,const Identity& id,const c::Settings& s,
                   neptun_core::Hz lo,neptun_core::Hz hi,bool force_tone_metrics=false,
                   bool suppress_tone_metrics=false){
    if((force_tone_metrics&&suppress_tone_metrics)||!valid(id)||!settings_validation::valid(s,lo,hi))return false;
#if !defined(NEPTUN_INDICATOR_WIRE_V1)
    if(id.response_id&&s.mode!=c::Mode::Manual)return false;
#endif
    for(size_t i=0;i<bytes;++i)p[i]=0;
    p[1]='N';p[2]='C';p[3]=version(id);
    private_codec::put32(p+4,id.index);private_codec::put32(p+8,id.count);private_codec::put64(p+12,id.epoch);
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    transfer_fields(p,reinterpret_cast<const uint8_t*>(&s),false);
#else
    private_codec::put64(p+20,s.profile_generation);private_codec::put64(p+28,s.id);
    private_codec::put64(p+36,uint64_t(s.range.start));private_codec::put64(p+44,uint64_t(s.range.stop));
    private_codec::put64(p+52,s.max_age_us);
    for(size_t i=0;i<sizeof field_offsets;++i){
        double v;std::memcpy(&v,reinterpret_cast<const uint8_t*>(&s)+field_offsets[i],sizeof v);
        put_double(p+64+8*i,v);
    }
#endif
    // Native setup requests or suppresses existing tone metrics without
    // changing the stored preference or any wire offsets. Preview/CAL
    // never emit sound. Live sessions retain instant SND/MUT switching.
    p[60]=uint8_t(s.mode);p[61]=uint8_t(!suppress_tone_metrics&&(s.audio||force_tone_metrics));
    private_codec::put32(p+232,s.avg_scale.segments);private_codec::put32(p+236,s.act_scale.segments);
    p[240]=id.audio_clock?1:0;p[241]=id.rf.rate;p[242]=id.rf.dc;p[243]=id.rf.average;
#if !defined(NEPTUN_INDICATOR_WIRE_V1)
    private_codec::put32(p+244,id.usable_hz);private_codec::put32(p+248,id.response_id);
#endif
    private_codec::put32(p+252,private_codec::checksum(p+1,251));p[0]=ready;return true;
}
template<class Out>
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool decode_bytes(const uint8_t* p,const Identity& expected,Out& out,
                   neptun_core::Hz lo,neptun_core::Hz hi){
    if(!match_header(p,expected,ready,'C')||p[60]>2||p[61]>1||p[62]||p[63])return false;
    if(p[240]!=(expected.audio_clock?1:0)||p[241]!=expected.rf.rate||p[242]!=expected.rf.dc||p[243]!=expected.rf.average)return false;
#if defined(NEPTUN_INDICATOR_WIRE_V1)
    for(size_t i=244;i<252;++i)if(p[i])return false;
#else
    if(private_codec::get32(p+244)!=expected.usable_hz||
       private_codec::get32(p+248)!=expected.response_id||
       (expected.response_id&&p[60]!=uint8_t(c::Mode::Manual)))return false;
#endif
    // Both wire frequencies are nonnegative signed 64-bit values.
    if((p[43]|p[51])&0x80u)return false;
    // No user defaults are required in decode staging. All named
    // fields are populated below, and validation precedes publication.
    #if defined(NEPTUN_A09_SPARSE_ENTRY) || defined(NEPTUN_A09_DIRECT_ENTRY) || defined(NEPTUN_A09_ZERO_DECODE) || defined(NEPTUN_A09_M4_COMPACT_SETUP)
    c::Settings s=settings_validation::zero_settings();
    #elif defined(__ARM_ARCH_6M__)
    c::Settings s=profiles::entry_defaults().settings;
    #else
    c::Settings s{};
    #endif
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    transfer_fields(reinterpret_cast<uint8_t*>(&s),p,true);
#else
    s.profile_generation=private_codec::get64(p+20);s.id=private_codec::get64(p+28);
    s.range={int64_t(private_codec::get64(p+36)),int64_t(private_codec::get64(p+44))};s.max_age_us=private_codec::get64(p+52);
    for(size_t i=0;i<sizeof field_offsets;++i){
        const double v=get_double(p+64+8*i);
        std::memcpy(reinterpret_cast<uint8_t*>(&s)+field_offsets[i],&v,sizeof v);
    }
#endif
    s.mode=static_cast<c::Mode>(p[60]);s.audio=p[61]!=0;
    s.avg_scale.segments=private_codec::get32(p+232);s.act_scale.segments=private_codec::get32(p+236);
    if constexpr(std::is_same<Out,settings_validation::CheckedSettings>::value)
        return out.assign(s,lo,hi);
    else{
        static_assert(std::is_same<Out,c::Settings>::value,"settings decoder output");
        if(!settings_validation::valid(s,lo,hi))return false;
        out=s;return true;
    }
}

inline bool encode(uint8_t (&p)[bytes],const Identity& id,const c::Settings& s,
                   neptun_core::Hz lo,neptun_core::Hz hi){
    return encode_bytes(p,id,s,lo,hi);
}
inline bool decode(const uint8_t (&p)[bytes],const Identity& id,c::Settings& s,
                   neptun_core::Hz lo,neptun_core::Hz hi){
    return decode_bytes(p,id,s,lo,hi);
}
inline bool decode_checked(const uint8_t (&p)[bytes],const Identity& id,
                           settings_validation::CheckedSettings& s,neptun_core::Hz lo,neptun_core::Hz hi){
    s.clear();
    return decode_bytes(p,id,s,lo,hi);
}
// All setup access occurs under the exclusive image lease, before the first
// CORE request. Acknowledgement is distinct from an accepted configuration.
constexpr uint8_t acknowledged=0xa7;
inline Identity identity_bytes(const uint8_t* p){
    return {private_codec::get64(p+12),private_codec::get32(p+4),private_codec::get32(p+8),p[240]==1,
        {p[241],p[242],p[243]}
#if !defined(NEPTUN_INDICATOR_WIRE_V1)
        ,private_codec::get32(p+244),private_codec::get32(p+248)
#endif
    };
}
inline Identity identity(const uint8_t (&p)[bytes]){return identity_bytes(p);}
inline void ack(uint8_t (&p)[bytes],const Identity& id,bool ok){
    for(size_t i=0;i<bytes;++i)p[i]=0;
    p[1]='N';p[2]='A';p[3]=version(id);
    private_codec::put32(p+4,id.index);private_codec::put32(p+8,id.count);private_codec::put64(p+12,id.epoch);
    p[20]=ok?1:2;p[21]=id.audio_clock?1:0;p[22]=id.rf.rate;p[23]=id.rf.dc;p[24]=id.rf.average;
#if !defined(NEPTUN_INDICATOR_WIRE_V1)
    private_codec::put32(p+25,id.usable_hz);private_codec::put32(p+29,id.response_id);
#endif
    private_codec::put32(p+252,private_codec::checksum(p+1,251));p[0]=acknowledged;
}
inline bool accept_ack(const uint8_t (&p)[bytes],const Identity& id){
    if(!match_header(p,id,acknowledged,'A')||p[20]!=1||p[21]!=(id.audio_clock?1:0)||p[22]!=id.rf.rate||p[23]!=id.rf.dc||p[24]!=id.rf.average)return false;
#if defined(NEPTUN_INDICATOR_WIRE_V1)
    for(size_t i=25;i<252;++i)if(p[i])return false;
#else
    if(private_codec::get32(p+25)!=id.usable_hz||private_codec::get32(p+29)!=id.response_id)return false;
    for(size_t i=33;i<252;++i)if(p[i])return false;
#endif
    return true;
}
class Window {
public:
    explicit Window(volatile uint8_t* data,size_t extent):data_(extent==512?data:nullptr){}
#if defined(__ARM_ARCH_6M__)
    __attribute__((noipa))
#endif
    bool empty() const {
        if(!data_)return false;
        w::shared_barrier();
        for(size_t i=256;i<512;++i)if(data_[i])return false;
        return true;
    }
    bool publish(const uint8_t (&p)[bytes],uint8_t prior){
        if(!data_)return false;
        auto* dst=data_+256;
        if(prior==0?!empty():dst[0]!=prior)return false;
        private_codec::publish(dst,p,bytes);return true;
    }
    bool snapshot(uint8_t (&p)[bytes],uint8_t marker)const{
        if(!data_)return false;
        const auto* src=data_+256;
        return private_codec::snapshot(src,p,bytes,marker);
    }
    bool clear_ack(){
        if(!data_||data_[256]!=acknowledged)return false;
        data_[256]=0;w::shared_barrier();
        for(size_t i=257;i<512;++i)data_[i]=0;
        w::shared_barrier();return empty();
    }
private:
    volatile uint8_t* data_;
};
}
