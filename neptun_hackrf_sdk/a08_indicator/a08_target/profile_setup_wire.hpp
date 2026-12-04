// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// INDICATOR-private setup proposal: only before opening the pinned CORE session.
// Never read or write this record during a pending CORE transaction.
#include "../a08_4/channel_state.hpp"
#include "ipc_wire.hpp"
#include <cstring>
namespace neptun_indicator::profile_setup {
namespace c=neptun_indicator::channel;
namespace w=neptun_ipc;
constexpr size_t bytes=256;
constexpr uint8_t ready=0xa6;
static_assert(sizeof(double)==8 && std::numeric_limits<double>::is_iec559,"binary64");
struct Identity {uint64_t epoch{};uint32_t index{},count{};};
inline bool valid(Identity i){return i.epoch&&i.count&&i.index<i.count;}
inline void put_double(uint8_t* p,double v){
    uint64_t u;std::memcpy(&u,&v,sizeof u);w::put64(p,u);
}
inline double get_double(const uint8_t* p){
    const uint64_t u=w::get64(p);double v;std::memcpy(&v,&u,sizeof v);return v;
}
inline bool encode(uint8_t (&p)[bytes],Identity id,const c::Settings& s,
                   neptun_core::Hz lo,neptun_core::Hz hi){
    if(!valid(id)||!c::valid(s,lo,hi)||s.avg_scale.segments!=60||s.act_scale.segments!=60)return false;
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
    w::put32(p+252,w::checksum(p+1,251));p[0]=ready;return true;
}
inline bool decode(const uint8_t (&p)[bytes],Identity expected,c::Settings& out,
                   neptun_core::Hz lo,neptun_core::Hz hi){
    if(!valid(expected)||p[0]!=ready||p[1]!='N'||p[2]!='C'||p[3]!=1||
       w::get32(p+4)!=expected.index||w::get32(p+8)!=expected.count||
       w::get64(p+12)!=expected.epoch||p[60]>2||p[61]>1||p[62]||p[63]||
       w::get32(p+252)!=w::checksum(p+1,251))return false;
    for(size_t i=240;i<252;++i)if(p[i])return false;
    const auto start=w::get64(p+36),stop=w::get64(p+44);
    if(start>uint64_t(INT64_MAX)||stop>uint64_t(INT64_MAX))return false;
    c::Settings s{};
    s.profile_generation=w::get64(p+20);s.id=w::get64(p+28);
    s.range={int64_t(start),int64_t(stop)};s.max_age_us=w::get64(p+52);
    s.mode=static_cast<c::Mode>(p[60]);s.audio=p[61]!=0;
    double v[21];for(size_t i=0;i<21;++i)v[i]=get_double(p+64+8*i);
    s.response={{v[0],v[1]},{v[2],v[3]}};
    s.background={v[4],v[5]};s.comparison={v[6],v[7]};s.peak={v[8],v[9]};
    s.avg_scale={v[10],v[11],v[12],w::get32(p+232)};
    s.act_scale={v[13],v[14],v[15],w::get32(p+236)};
    s.tone_scale={v[16],v[17],v[18],v[19],v[20]};
    if(!c::valid(s,lo,hi)||s.avg_scale.segments!=60||s.act_scale.segments!=60)return false;
    out=s;return true;
}
}
