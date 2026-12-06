// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// INDICATOR-private setup proposal: only before opening the pinned CORE session.
// Never read or write this record during a pending CORE transaction.
#include "settings_validation.hpp"
#if defined(__ARM_ARCH_6M__)
#include "profile_editor.hpp"
#endif
#include "ipc_shared.hpp"
#include "band_plan.hpp"
#include <cstring>
namespace neptun_indicator::profile_setup {
namespace c=neptun_indicator::channel;
namespace w=neptun_ipc;
constexpr size_t bytes=256;
constexpr uint8_t ready=0xa6;
static_assert(sizeof(double)==8 && std::numeric_limits<double>::is_iec559,"binary64");
struct Identity {uint64_t epoch{};uint32_t index{},count{};bool audio_clock{};band_plan::Config rf{};};
inline bool valid(Identity i){return i.epoch&&i.count&&i.index<i.count&&band_plan::valid(i.rf);}
inline void put_double(uint8_t* p,double v){
    uint64_t u;std::memcpy(&u,&v,sizeof u);w::put64(p,u);
}
inline double get_double(const uint8_t* p){
    const uint64_t u=w::get64(p);double v;std::memcpy(&v,&u,sizeof v);return v;
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool encode(uint8_t (&p)[bytes],Identity id,const c::Settings& s,
                   neptun_core::Hz lo,neptun_core::Hz hi){
    if(!valid(id)||!settings_validation::valid(s,lo,hi))return false;
    for(size_t i=0;i<bytes;++i)p[i]=0;
    p[1]='N';p[2]='C';p[3]=1;
    w::put32(p+4,id.index);w::put32(p+8,id.count);w::put64(p+12,id.epoch);
    w::put64(p+20,s.profile_generation);w::put64(p+28,s.id);
    w::put64(p+36,uint64_t(s.range.start));w::put64(p+44,uint64_t(s.range.stop));
    w::put64(p+52,s.max_age_us);p[60]=uint8_t(s.mode);p[61]=uint8_t(s.audio);
    const double v[]={s.response.avg.attack,s.response.avg.release,s.response.act.attack,s.response.act.release,
      s.background.rise,s.background.fall,s.comparison.threshold_db,s.comparison.hysteresis_db,
      s.peak.hold,s.peak.release,s.avg_scale.low,s.avg_scale.step,s.avg_scale.hysteresis,
      s.act_scale.low,s.act_scale.step,s.act_scale.hysteresis,s.tone_scale.low,s.tone_scale.high,
      s.tone_scale.min_hz,s.tone_scale.max_hz,s.tone_scale.squelch};
    static_assert(sizeof v==168,"full settings");
    for(size_t i=0;i<21;++i)put_double(p+64+8*i,v[i]);
    w::put32(p+232,s.avg_scale.segments);w::put32(p+236,s.act_scale.segments);
    p[240]=id.audio_clock?1:0;p[241]=id.rf.rate;p[242]=id.rf.dc;p[243]=id.rf.average;w::put32(p+252,w::checksum(p+1,251));p[0]=ready;return true;
}
inline bool decode(const uint8_t (&p)[bytes],Identity expected,c::Settings& out,
                   neptun_core::Hz lo,neptun_core::Hz hi){
    if(!valid(expected)||p[0]!=ready||p[1]!='N'||p[2]!='C'||p[3]!=1||
       w::get32(p+4)!=expected.index||w::get32(p+8)!=expected.count||
       w::get64(p+12)!=expected.epoch||p[60]>2||p[61]>1||p[62]||p[63]||
       w::get32(p+252)!=w::checksum(p+1,251))return false;
    if(p[240]!=(expected.audio_clock?1:0)||p[241]!=expected.rf.rate||p[242]!=expected.rf.dc||p[243]!=expected.rf.average)return false;
    for(size_t i=244;i<252;++i)if(p[i])return false;
    const auto start=w::get64(p+36),stop=w::get64(p+44);
    if(start>uint64_t(INT64_MAX)||stop>uint64_t(INT64_MAX))return false;
    #if defined(__ARM_ARCH_6M__)
    c::Settings s=profiles::entry_defaults().settings;
    #else
    c::Settings s{};
    #endif
    s.profile_generation=w::get64(p+20);s.id=w::get64(p+28);
    s.range={int64_t(start),int64_t(stop)};s.max_age_us=w::get64(p+52);
    s.mode=static_cast<c::Mode>(p[60]);s.audio=p[61]!=0;
    double v[21];for(size_t i=0;i<21;++i)v[i]=get_double(p+64+8*i);
    s.response={{v[0],v[1]},{v[2],v[3]}};
    s.background={v[4],v[5]};s.comparison={v[6],v[7]};s.peak={v[8],v[9]};
    s.avg_scale={v[10],v[11],v[12],w::get32(p+232)};
    s.act_scale={v[13],v[14],v[15],w::get32(p+236)};
    s.tone_scale={v[16],v[17],v[18],v[19],v[20]};
    if(!settings_validation::valid(s,lo,hi))return false;
    out=s;return true;
}

// All setup access occurs under the exclusive image lease, before the first
// CORE request. Acknowledgement is distinct from an accepted configuration.
constexpr uint8_t acknowledged=0xa7;
inline Identity identity(const uint8_t (&p)[bytes]){
    return {w::get64(p+12),w::get32(p+4),w::get32(p+8),p[240]==1,{p[241],p[242],p[243]}};
}
inline void ack(uint8_t (&p)[bytes],Identity id,bool ok){
    for(size_t i=0;i<bytes;++i)p[i]=0;
    p[1]='N';p[2]='A';p[3]=1;
    w::put32(p+4,id.index);w::put32(p+8,id.count);w::put64(p+12,id.epoch);
    p[20]=ok?1:2;p[21]=id.audio_clock?1:0;p[22]=id.rf.rate;p[23]=id.rf.dc;p[24]=id.rf.average;w::put32(p+252,w::checksum(p+1,251));p[0]=acknowledged;
}
inline bool accept_ack(const uint8_t (&p)[bytes],Identity id){
    if(!valid(id)||p[0]!=acknowledged||p[1]!='N'||p[2]!='A'||p[3]!=1||
       w::get32(p+4)!=id.index||w::get32(p+8)!=id.count||w::get64(p+12)!=id.epoch||
       p[20]!=1||p[21]!=(id.audio_clock?1:0)||p[22]!=id.rf.rate||p[23]!=id.rf.dc||p[24]!=id.rf.average||w::get32(p+252)!=w::checksum(p+1,251))return false;
    for(size_t i=25;i<252;++i)if(p[i])return false;
    return true;
}
class Window {
public:
    explicit Window(volatile uint8_t* data,size_t extent):data_(extent==512?data:nullptr){}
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
        dst[0]=0;w::shared_barrier();
        for(size_t i=1;i<bytes;++i)dst[i]=p[i];
        w::shared_barrier();dst[0]=p[0];w::shared_barrier();return true;
    }
    bool snapshot(uint8_t (&p)[bytes],uint8_t marker)const{
        if(!data_)return false;
        const auto* src=data_+256;
        if(src[0]!=marker)return false;
        w::shared_barrier();
        for(size_t i=0;i<bytes;++i)p[i]=src[i];
        w::shared_barrier();
        for(size_t i=0;i<bytes;++i)if(src[i]!=p[i])return false;
        return p[0]==marker;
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
