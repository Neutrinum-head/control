// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ipc_shared.hpp"
#include "private_codec.hpp"
#include <cstring>
#include <cstddef>
#include <type_traits>
namespace neptun_indicator::rf_diag {
namespace w=neptun_ipc;
// Only called by the serialized owner after transport retirement.
#if defined(__ARM_ARCH_6M__) || (defined(__ARM_ARCH_7EM__) && !defined(NEPTUN_RF_CAL_ROLE))
#define NEPTUN_SLOT_SHARED __attribute__((noipa))
#else
#define NEPTUN_SLOT_SHARED
#endif
NEPTUN_SLOT_SHARED inline bool read_slot(volatile uint8_t* b,size_t extent,uint8_t marker,uint8_t (&p)[64]){
    if(!b||extent!=512)return false;
    const auto* src=b+w::window_offset+w::request_offset;
    return private_codec::snapshot(src,p,sizeof p,marker);
}
NEPTUN_SLOT_SHARED inline void write_slot(volatile uint8_t* b,const uint8_t (&p)[64]){
    auto* dst=b+w::window_offset+w::request_offset;
    private_codec::publish(dst,p,sizeof p);
}
#undef NEPTUN_SLOT_SHARED
// Last single 2048-sample raw block, except peak_power is the maximum
// over all completed blocks in the same averaging transaction. F1 timing
// is total capture/DSP time over acquired blocks, excluding settle/IPC.
// ADC counts, not dBm. Private F record fits the existing retired slot.
struct Stats {
    int32_t sum_i{},sum_q{};
    uint32_t sum_power{},peak_power{},rails{},rate{},capture_ms{},dsp_ms{};
    uint32_t noise_candidate{}; // zero unavailable, otherwise unqualified signed db10
    uint32_t noise_bw_hz{}; // digital finite-row noise integral, not analog RF ENBW
    // F1 private retired record: expected and physically completed
    // IQ blocks. Density always describes the last block only.
    // Zero is the legacy D record, never a proof of capture coverage.
    uint32_t coverage{};
};
#if !defined(NEPTUN_RF_CAL_ROLE)
// Same private diagnostic record and wide timing storage. Valid finite
// DSP timing is saturated to the low 16 bits; 4095 denotes an out-of-range
// pitch. Mode: 0 SND, 1 ACT, 2 MIX, 3 MUT.
inline constexpr uint32_t tone_diag(uint32_t ms,unsigned mode,unsigned hz){
    return (ms>65535u?65535u:ms)|((hz>4095u?4095u:hz)<<16)|((mode&3u)<<28);
}
inline constexpr unsigned tone_mode(uint32_t packed){return (packed>>28)&3u;}
inline constexpr unsigned tone_hz(uint32_t packed){return (packed>>16)&4095u;}
inline constexpr unsigned dsp_timing(uint32_t packed){return packed&65535u;}
constexpr uint32_t audio_acknowledged_bit=1u<<31;
#endif
inline uint32_t coverage(unsigned expected,unsigned acquired){
    return expected|(acquired<<8);
}
inline bool coverage_valid(uint32_t c){
    const unsigned expected=c&255u,acquired=c>>8;
    return expected&&expected<=8&&!(expected&(expected-1))&&acquired&&acquired<=expected;
}
inline bool full_coverage(uint32_t c){
    return c==0x101u||c==0x202u||c==0x404u||c==0x808u;
}
inline bool status_matches(const Stats& s,uint8_t status){
    // Legacy diagnostics remain readable, but cannot attest F1 coverage.
    if(status==uint8_t(w::Status::Complete))
        return !s.coverage||(!s.rails&&full_coverage(s.coverage));
    return status==uint8_t(w::Status::NoData)&&!s.noise_candidate&&!s.noise_bw_hz;
}
// Deliberately no bit representing qualified background. This private
// diagnostic can never authorize noise-only learning or calibrated units.
inline uint32_t candidate(int16_t density){
    return density>=-2000&&density<=100?0x10000u|uint16_t(density):0u;
}
inline bool candidate_valid(uint32_t code){
    return !code||((code&0xffff0000u)==0x10000u&&
        uint16_t(code+2000u)<=2100u);
}
inline void retain_capture_peak(Stats& last,uint32_t& maximum){
    if(last.peak_power>maximum)maximum=last.peak_power;
    last.peak_power=maximum;
}
#if defined(__ARM_ARCH_6M__) || (defined(__ARM_ARCH_7EM__) && defined(NEPTUN_A09_SHARED))
__attribute__((noipa))
#endif
inline bool valid(const Stats& s){
#if !defined(NEPTUN_RF_CAL_ROLE) && !defined(__ARM_ARCH_7EM__)
    if(uint32_t(s.sum_i)+262144u>522240u||uint32_t(s.sum_q)+262144u>522240u||
       s.peak_power>32768||s.sum_power>2048u*s.peak_power||
       (s.rate!=5000000&&s.rate!=10000000&&s.rate!=20000000))return false;
    // A full F1 code already proves a legal block count. Legacy D has
    // no coverage word. Neither path confers Complete status by itself.
    if(!s.noise_candidate)
        return !s.noise_bw_hz&&s.rails<=2048&&(!s.coverage||coverage_valid(s.coverage));
    return !s.rails&&s.noise_bw_hz-1u<2u*s.rate&&candidate_valid(s.noise_candidate)&&
        (!s.coverage||full_coverage(s.coverage));
#else
    return uint32_t(s.sum_i)+262144u<=522240u&&uint32_t(s.sum_q)+262144u<=522240u&&
        s.peak_power<=32768&&s.sum_power<=2048u*s.peak_power&&s.rails<=2048&&
        candidate_valid(s.noise_candidate)&&(!s.rails||!s.noise_candidate)&&
        (!s.coverage||(coverage_valid(s.coverage)&&(!s.noise_candidate||full_coverage(s.coverage))))&&
        ((!s.noise_candidate&&!s.noise_bw_hz)||(s.noise_candidate&&s.noise_bw_hz&&s.noise_bw_hz<=2u*s.rate))&&
        (s.rate==5000000||s.rate==10000000||s.rate==20000000);
#endif
}
#if defined(__ARM_ARCH_6M__) || (defined(__ARM_ARCH_7EM__) && (defined(NEPTUN_A09_SHARED) || !defined(NEPTUN_RF_CAL_ROLE)))
__attribute__((noipa))
#endif
inline bool completion_status(const w::SharedWindow& wire,w::Identity id,uint8_t& status){
    uint8_t done[32];
    if(!wire.snapshot(w::Kind::Completion,id,done,sizeof done))return false;
    status=done[24];return true;
}
#if !defined(NEPTUN_RF_CAL_ROLE)
// Both commands have the same checked transport, reserved bytes and identity.
// G permits any retired non-Fault completion; P requires Complete.
#if defined(__ARM_ARCH_6M__) || defined(__ARM_ARCH_7EM__)
__attribute__((always_inline))
#endif
inline bool read_control(volatile uint8_t* b,size_t extent,w::Identity id,uint8_t marker,uint8_t type,bool require_complete,uint8_t (&p)[64]){
    if(!b||extent!=512||!w::valid(id))return false;
    w::SharedWindow wire(b,extent);
    uint8_t status=0;
    if(!completion_status(wire,id,status)||status==uint8_t(w::Status::Fault)||
       (require_complete&&status!=uint8_t(w::Status::Complete))||
       !read_slot(b,extent,marker,p)||!private_codec::retired_header(p,id,type)||p[6]||p[7])return false;
    for(unsigned i=20;i<60;++i)if(p[i])return false;
    return true;
}
// Shared checked command receiver. Return packed payload plus one, or zero
// on rejection. No output is exposed before identity/status/checksum checks.
#if defined(__ARM_ARCH_6M__) || defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
#if defined(NEPTUN_D16_LOCAL) && defined(__ARM_ARCH_6M__) && !defined(NEPTUN_RF_CAL_ROLE)
__attribute__((optimize("no-tree-sra")))
#endif
inline unsigned read_command(volatile uint8_t* b,size_t extent,w::Identity id,uint8_t marker,bool pcm){
    const bool request=marker==(pcm?0xae:0xab);
    if(!request&&marker!=(pcm?0xaf:0xac))return 0;
    uint8_t p[64];
    if(!read_control(b,extent,id,marker,pcm?'P':'G',pcm,p))return 0;
    const unsigned v=p[4],a=p[5];
    if(pcm){
        if(v<1||v>2||a>240||(request&&a))return 0;
    }else if(v>=8||a)return 0;
    return 1u+v+(a<<8);
}
#if defined(__ARM_ARCH_6M__) || defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline void write_control(volatile uint8_t* b,w::Identity id,uint8_t marker,uint8_t type,uint8_t value,uint8_t aux){
    uint8_t p[64];private_codec::encode_retired(p,id,marker,type,value,aux,0);
    write_slot(b,p);
}
#endif
// A distinct empty retirement record carries the qualified identity and
// status when no ADC/overload record exists. No hardware inference here:
// the serialized M4 owner must establish physical quiescence first.
constexpr uint8_t empty_marker=0xad;
inline bool empty_valid(const uint8_t (&p)[64],w::Identity id,uint8_t status){
    if(p[0]!=empty_marker||!w::valid(id)||!w::status_valid(status)||
       status==uint8_t(w::Status::Fault)||p[4]!=status||
       !private_codec::retired_header(p,id,'R'))return false;
    for(unsigned i=5;i<8;++i)if(p[i])return false;
    for(unsigned i=20;i<60;++i)if(p[i])return false;
    return true;
}
inline bool publish_empty(volatile uint8_t* b,size_t extent,w::Identity id){
    if(!b||extent!=512)return false;
    w::SharedWindow wire(b,extent);
    uint8_t status=0,p[64];
    if(!completion_status(wire,id,status)||status==uint8_t(w::Status::Fault)||
       !wire.snapshot(w::Kind::Request,id,p,sizeof p))return false;
#if defined(NEPTUN_RF_CAL_ROLE)
    for(unsigned i=0;i<64;++i)p[i]=0;
    p[0]=empty_marker;p[1]='N';p[2]='R';p[3]=1;p[4]=status;
    private_codec::put32(p+8,id.transaction);private_codec::put64(p+12,id.epoch);
    private_codec::put32(p+60,private_codec::checksum(p+1,59));
#else
    private_codec::encode_retired(p,id,empty_marker,'R',status,0,0);
#endif
    write_slot(b,p);return true;
}
inline bool completion(const w::SharedWindow& wire,w::Identity id){
    uint8_t status=0;
    return completion_status(wire,id,status)&&
        (status==uint8_t(w::Status::Complete)||status==uint8_t(w::Status::NoData));
}
// Explicit LE word codec; verified contiguous payload, no typed aliasing.
static_assert(std::is_standard_layout<Stats>::value&&sizeof(Stats)==44&&
    offsetof(Stats,sum_power)==8&&offsetof(Stats,peak_power)==12&&
    offsetof(Stats,rails)==16&&offsetof(Stats,rate)==20&&
    offsetof(Stats,capture_ms)==24&&offsetof(Stats,dsp_ms)==28&&
    offsetof(Stats,noise_candidate)==32&&offsetof(Stats,noise_bw_hz)==36&&
    offsetof(Stats,coverage)==40,"RF diagnostic payload layout");
enum class PublishResult:uint8_t {InvalidStats,Failed,Published};
#if defined(NEPTUN_A09_OUTLINE) && defined(__ARM_ARCH_7EM__)
__attribute__((noipa))
#endif
inline PublishResult publish_once(volatile uint8_t* b,size_t extent,w::Identity id,const Stats& s){
    if(!b||extent!=512)return PublishResult::Failed;
    if(!valid(s))return PublishResult::InvalidStats;
    w::SharedWindow wire(b,extent);
    uint8_t status=0;
    if(!completion_status(wire,id,status)||
       (status!=uint8_t(w::Status::Complete)&&status!=uint8_t(w::Status::NoData)))return PublishResult::Failed;
    if(status==uint8_t(w::Status::Complete)&&!status_matches(s,status))return PublishResult::Failed;
    const bool complete=status==uint8_t(w::Status::Complete);
    // Every byte is written before publication. Checksum excludes
    // byte zero and the checksum destination itself.
    uint8_t p[64];
    // Distinct record type: a legacy D reader cannot misinterpret F1
    // coverage as part of its own format. Shared size and CORE ABI unchanged.
    p[1]='N';p[2]=s.coverage?'F':'D';p[3]=1;
    private_codec::put32(p+4,s.coverage);
    private_codec::put32(p+8,id.transaction);private_codec::put64(p+12,id.epoch);
    private_codec::put32(p+20,uint32_t(s.sum_i));private_codec::put32(p+24,uint32_t(s.sum_q));
    const auto* payload=reinterpret_cast<const unsigned char*>(&s);
    // This is a local immutable byte buffer, not shared/volatile IPC.
    // On the verified little-endian target, the asserted contiguous
    // unsigned words already have the exact canonical wire encoding.
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__==__ORDER_LITTLE_ENDIAN__
    std::memcpy(p+28,payload+8,24);
#else
    for(unsigned offset=8;offset<32;offset+=4){
        uint32_t word;std::memcpy(&word,payload+offset,4);
        private_codec::put32(p+20+offset,word);
    }
#endif
    private_codec::put32(p+52,complete?s.noise_candidate:0);
    private_codec::put32(p+56,complete?s.noise_bw_hz:0);
    private_codec::put32(p+60,private_codec::checksum(p+1,59));
    p[0]=0xaa;write_slot(b,p);return PublishResult::Published;
}
inline bool publish(volatile uint8_t* b,size_t extent,w::Identity id,const Stats& s){
    return publish_once(b,extent,id,s)==PublishResult::Published;
}
#if defined(__ARM_ARCH_6M__) || (defined(__ARM_ARCH_7EM__) && defined(NEPTUN_A09_SPLIT_PIPELINE))
__attribute__((noipa))
#endif
inline bool decode_stats(const uint8_t (&p)[64],w::Identity id,Stats& s){
    if(p[0]!=0xaa||(p[2]!='D'&&p[2]!='F')||!private_codec::retired_header(p,id,p[2]))return false;
    s.coverage=private_codec::get32(p+4);
    if((p[2]=='F')!=bool(s.coverage))return false;
    const uint32_t a=private_codec::get32(p+20),q=private_codec::get32(p+24);
    // Decode bounded two's-complement without implementation-defined casts.
    if(a+262144u>522240u||q+262144u>522240u)return false;
#if defined(NEPTUN_A09_CHECKED_IPC) && defined(__BYTE_ORDER__) && __BYTE_ORDER__==__ORDER_LITTLE_ENDIAN__ && !defined(__ARM_ARCH_7EM__)
    // Exact int32_t representation and asserted contiguous byte layout.
    // Signed sum bounds were checked above, before copying any payload.
    static_assert(INT32_MIN==(-2147483647-1)&&offsetof(Stats,sum_i)==0&&offsetof(Stats,sum_q)==4,
                  "two's complement signed diagnostic words");
    std::memcpy(reinterpret_cast<unsigned char*>(&s),p+20,40);
#else
    s.sum_i=a<=260096?int32_t(a):-int32_t(0u-a);
    s.sum_q=q<=260096?int32_t(q):-int32_t(0u-q);
    auto* payload=reinterpret_cast<unsigned char*>(&s);
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__==__ORDER_LITTLE_ENDIAN__
    std::memcpy(payload+8,p+28,32);
#else
    for(unsigned offset=8;offset<40;offset+=4){
        const uint32_t word=private_codec::get32(p+20+offset);
        std::memcpy(payload+offset,&word,4);
    }
#endif
#endif
    return valid(s);
}
inline bool collect(volatile uint8_t* b,size_t extent,w::Identity id,Stats& s){
    if(!b||extent!=512)return false;
    w::SharedWindow wire(b,extent);
    uint8_t status=0,p[64];
    return completion_status(wire,id,status)&&read_slot(b,extent,0xaa,p)&&
        decode_stats(p,id,s)&&status_matches(s,status);
}
}
