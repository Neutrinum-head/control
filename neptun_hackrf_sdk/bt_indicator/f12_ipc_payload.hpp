// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "f12_feature_transaction.hpp"
// Serialized finite laboratory result only. Not a physical address, DMA proof,
// memory reservation or a replacement for the native RX completion contract.
namespace neptun::f12::ipc {
constexpr unsigned payload_bytes=240, descriptor_bytes=24;
struct Payload { uint8_t b[payload_bytes]{}; };
struct Descriptor { uint8_t b[descriptor_bytes]{}; };
inline void put16(uint8_t* p,uint32_t v){p[0]=uint8_t(v);p[1]=uint8_t(v>>8);}
inline uint32_t get16(const uint8_t* p){return uint32_t(p[0])|(uint32_t(p[1])<<8);}
inline void put32(uint8_t* p,uint32_t v){for(unsigned k=0;k<4;++k)p[k]=uint8_t(v>>(8*k));}
inline uint32_t get32(const uint8_t* p){uint32_t v=0;for(unsigned k=0;k<4;++k)v|=uint32_t(p[k])<<(8*k);return v;}
inline uint32_t digest(const uint8_t* p,unsigned n){uint32_t h=2166136261u;for(unsigned i=0;i<n;++i)h=(h^p[i])*16777619u;return h;}
inline bool valid(const Features& f){
    const auto& s=f.scope; const auto& t=s.timing; const uint32_t n=s.count;
    constexpr uint32_t limit=uint32_t(max_envelope)*max_envelope;
    if(!f.sequence||!s.context.valid()||s.context.fs!=4000000u||s.first||
        (n!=398u&&n!=2034u)||s.bins!=scope_bins||t.saturated||
        f.components.dc_q8>limit||f.components.ac_q8>limit||
        uint64_t(f.components.dc_q8)+f.components.ac_q8>uint64_t(limit)+1u)return false;
    if(t.widths>n/2u||t.width_sum>n-1u||t.width_sum<t.widths||
       (!t.widths&&t.width_sum)||t.periods!=(t.widths?t.widths-1u:0u))return false;
    if(!t.periods){if(t.period_min||t.period_max||t.period_sum)return false;}
    else {
        if(!t.period_min||t.period_max<t.period_min||t.period_sum>n-1u)return false;
        if(t.periods==1){if(t.period_min!=t.period_max||t.period_sum!=t.period_min)return false;}
        else {
            const uint64_t ends=uint64_t(t.period_min)+t.period_max;
            if(t.period_sum<ends+uint64_t(t.periods-2u)*t.period_min||
               t.period_sum>ends+uint64_t(t.periods-2u)*t.period_max)return false;
        }
    }
    for(const auto& b:s.trace)if(b.lo>b.hi||b.hi>max_envelope)return false;
    return true;
}
inline bool encode_bytes(const Features& f,uint8_t (&p)[payload_bytes]){
    if(!valid(f))return false;
    // No native padding or pointer on the wire. All 64 min/max pairs are
    // lossless 12-bit fields (max_envelope=2896), not display quantization.
    const auto& s=f.scope;const auto& t=s.timing;
    p[0]='F';p[1]='1';p[2]=1;p[3]=0;
    put32(p+4,f.sequence);put32(p+8,s.context.epoch);
    put16(p+12,s.count);put16(p+14,s.context.low);put16(p+16,s.context.high);
    p[18]=s.context.period_spread_pct;p[19]=0;
    put32(p+20,f.components.dc_q8);put32(p+24,f.components.ac_q8);
    put32(p+28,uint32_t(t.width_sum));put32(p+32,uint32_t(t.period_sum));
    put16(p+36,t.period_min);put16(p+38,t.period_max);put16(p+40,t.widths);put16(p+42,t.periods);
    put32(p+44,s.context.fs);
    for(unsigned j=0;j<scope_bins;++j){const uint32_t v=uint32_t(s.trace[j].lo)|(uint32_t(s.trace[j].hi)<<12);auto* b=p+48+3*j;b[0]=uint8_t(v);b[1]=uint8_t(v>>8);b[2]=uint8_t(v>>16);}
    return true;
}
inline bool encode(const Features& f,Payload& out){return encode_bytes(f,out.b);}
inline bool decode_bytes(const uint8_t (&p)[payload_bytes],uint32_t seq,const Context& expected,Features& out){
    if(p[0]!='F'||p[1]!='1'||p[2]!=1||p[3]||p[19]||!seq||get32(p+4)!=seq)return false;
    Features f{};auto& s=f.scope;auto& t=s.timing;f.sequence=seq;
    s.context={get32(p+8),get32(p+44),uint16_t(get16(p+14)),uint16_t(get16(p+16)),p[18]};
    if(!s.context.same(expected))return false;
    s.count=uint16_t(get16(p+12));s.bins=scope_bins;
    f.components={get32(p+20),get32(p+24)};
    t.width_sum=get32(p+28);t.period_sum=get32(p+32);t.period_min=get16(p+36);t.period_max=get16(p+38);t.widths=uint16_t(get16(p+40));t.periods=uint16_t(get16(p+42));
    for(unsigned j=0;j<scope_bins;++j){const auto* b=p+48+3*j;const uint32_t v=uint32_t(b[0])|(uint32_t(b[1])<<8)|(uint32_t(b[2])<<16);s.trace[j]={uint16_t(v&4095u),uint16_t(v>>12)};}
    if(!valid(f))return false;
    out=f;return true;
}
inline bool decode(const Payload& in,uint32_t seq,const Context& expected,Features& out){return decode_bytes(in.b,seq,expected,out);}
inline void describe_bytes(const uint8_t (&p)[payload_bytes],uint32_t seq,uint32_t epoch,uint8_t (&d)[descriptor_bytes]){
    d[0]='F';d[1]='D';d[2]=1;d[3]=0;
    put32(d+4,seq);put32(d+8,epoch);put32(d+12,digest(p,payload_bytes));put32(d+16,~seq);put32(d+20,digest(d,20));
}
inline void describe(const Payload& p,uint32_t seq,uint32_t epoch,Descriptor& out){describe_bytes(p.b,seq,epoch,out.b);}
inline bool verify_bytes(const uint8_t (&d)[descriptor_bytes],const uint8_t (&p)[payload_bytes],uint32_t seq,uint32_t epoch){
    return seq&&epoch&&d[0]=='F'&&d[1]=='D'&&d[2]==1&&!d[3]&&get32(d+4)==seq&&get32(d+8)==epoch&&get32(d+16)==~seq&&get32(d+20)==digest(d,20)&&get32(d+12)==digest(p,payload_bytes);
}
inline bool verify(const Descriptor& in,const Payload& p,uint32_t seq,uint32_t epoch){return verify_bytes(in.b,p.b,seq,epoch);}
static_assert(max_envelope<4096u&&48+3*scope_bins==payload_bytes,"exact wire extent");
static_assert(sizeof(Payload)==240&&sizeof(Descriptor)==24,"wire size");
// Model of serialized, exclusive publication. No shared-memory writes. The
// real owner MUST verify the transport and quiet state independently, and
// prove fixed slot placement and the lifetime through consumption. Nothing
// in this class grants hardware ownership or establishes memory ordering.
class Slot {
    Payload payload_{};Descriptor desc_{};
    uint32_t last_sequence_=0;
    Context last_context_{};
    bool available_=false,fault_=false;
public:
    bool publish(const Features& f,const BlockEvidence& e){
        if(fault_)return false;
        if(!e.ownership_known){fault_=true;available_=false;return false;}
        if(available_)return false; // outstanding lease cannot be overwritten
        if(!e.complete||!e.immutable||!e.valid||e.sequence!=f.sequence||e.epoch!=f.scope.context.epoch||f.sequence<=last_sequence_||e.epoch<last_context_.epoch||
           (last_sequence_&&e.epoch==last_context_.epoch&&!f.scope.context.same(last_context_))||!encode(f,payload_))return false;
        describe(payload_,f.sequence,e.epoch,desc_);last_sequence_=f.sequence;last_context_=f.scope.context;available_=true;return true;
    }
    bool read(uint32_t seq,const Context& ctx,const BlockEvidence& e,Features& out)const{
        return !fault_&&available_&&e.ownership_known&&e.complete&&e.immutable&&e.valid&&e.sequence==seq&&e.epoch==ctx.epoch&&verify(desc_,payload_,seq,ctx.epoch)&&decode(payload_,seq,ctx,out);
    }
    // External proof of consumer retirement. A matching sequence is not proof.
    bool retire(uint32_t seq,uint32_t epoch,bool consumer_retired){
        if(fault_||!available_||seq!=last_sequence_||epoch!=last_context_.epoch||!consumer_retired)return false;
        available_=false;return true;
    }
    void ownership_fault(){fault_=true;available_=false;}
};
} // namespace neptun::f12::ipc
