// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ipc_shared.hpp"
#include "private_codec.hpp"
namespace neptun_indicator::rf_diag {
namespace w=neptun_ipc;
// Only called by the serialized owner after transport retirement.
#if defined(__ARM_ARCH_6M__)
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
inline uint32_t coverage(unsigned expected,unsigned acquired){
    return expected|(acquired<<8);
}
inline bool coverage_valid(uint32_t c){
    const unsigned expected=c&255u,acquired=c>>8;
    return (expected==1||expected==2||expected==4||expected==8)&&acquired&&acquired<=expected;
}
inline bool full_coverage(uint32_t c){
    return coverage_valid(c)&&(c&255u)==(c>>8);
}
inline bool status_matches(const Stats& s,uint8_t status){
    // Legacy diagnostics remain readable, but cannot attest F1 coverage.
    if(status==uint8_t(w::Status::Complete))
        return !s.coverage||full_coverage(s.coverage);
    return status==uint8_t(w::Status::NoData)&&!s.noise_candidate&&!s.noise_bw_hz;
}
// Deliberately no bit representing qualified background. This private
// diagnostic can never authorize noise-only learning or calibrated units.
inline uint32_t candidate(int16_t density){
    return density>=-2000&&density<=100?0x10000u|uint16_t(density):0u;
}
inline bool candidate_valid(uint32_t code){
    return !code||((code&0xffff0000u)==0x10000u&&
        ((code&0xffffu)<=100u||(code&0xffffu)>=63536u));
}
inline void retain_capture_peak(Stats& last,uint32_t& maximum){
    if(last.peak_power>maximum)maximum=last.peak_power;
    last.peak_power=maximum;
}
#if defined(__ARM_ARCH_6M__) || (defined(__ARM_ARCH_7EM__) && defined(NEPTUN_A09_SHARED))
__attribute__((noipa))
#endif
inline bool valid(const Stats& s){
    return s.sum_i>=-262144&&s.sum_i<=260096&&s.sum_q>=-262144&&s.sum_q<=260096&&
        s.peak_power<=32768&&s.sum_power<=2048u*s.peak_power&&s.rails<=2048&&
        candidate_valid(s.noise_candidate)&&(!s.rails||!s.noise_candidate)&&
        (!s.coverage||(coverage_valid(s.coverage)&&(!s.noise_candidate||full_coverage(s.coverage))))&&
        ((!s.noise_candidate&&!s.noise_bw_hz)||(s.noise_candidate&&s.noise_bw_hz&&s.noise_bw_hz<=2u*s.rate))&&
        (s.rate==5000000||s.rate==10000000||s.rate==20000000);
}
#if defined(__ARM_ARCH_6M__) || (defined(__ARM_ARCH_7EM__) && defined(NEPTUN_A09_SHARED))
__attribute__((noipa))
#endif
inline bool completion_status(const w::SharedWindow& wire,w::Identity id,uint8_t& status){
    uint8_t done[32];
    if(!wire.snapshot(w::Kind::Completion,id,done,sizeof done))return false;
    status=done[24];return true;
}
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
    for(unsigned i=0;i<64;++i)p[i]=0;
    p[0]=empty_marker;p[1]='N';p[2]='R';p[3]=1;p[4]=status;
    private_codec::put32(p+8,id.transaction);private_codec::put64(p+12,id.epoch);
    private_codec::put32(p+60,private_codec::checksum(p+1,59));
    write_slot(b,p);return true;
}
inline bool completion(const w::SharedWindow& wire,w::Identity id){
    uint8_t status=0;
    return completion_status(wire,id,status)&&
        (status==uint8_t(w::Status::Complete)||status==uint8_t(w::Status::NoData));
}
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
    if(status==uint8_t(w::Status::Complete)&&s.coverage&&!full_coverage(s.coverage))return PublishResult::Failed;
    const bool complete=status==uint8_t(w::Status::Complete);
    uint8_t p[64];for(unsigned i=0;i<64;++i)p[i]=0;
    // Distinct record type: a legacy D reader cannot misinterpret F1
    // coverage as part of its own format. Shared size and CORE ABI unchanged.
    p[1]='N';p[2]=s.coverage?'F':'D';p[3]=1;
    private_codec::put32(p+4,s.coverage);
    private_codec::put32(p+8,id.transaction);private_codec::put64(p+12,id.epoch);
    private_codec::put32(p+20,uint32_t(s.sum_i));private_codec::put32(p+24,uint32_t(s.sum_q));
    private_codec::put32(p+28,s.sum_power);private_codec::put32(p+32,s.peak_power);
    private_codec::put32(p+36,s.rails);private_codec::put32(p+40,s.rate);
    private_codec::put32(p+44,s.capture_ms);private_codec::put32(p+48,s.dsp_ms);
    private_codec::put32(p+52,complete?s.noise_candidate:0);
    private_codec::put32(p+56,complete?s.noise_bw_hz:0);
    private_codec::put32(p+60,private_codec::checksum(p+1,59));
    p[0]=0xaa;write_slot(b,p);return PublishResult::Published;
}
inline bool publish(volatile uint8_t* b,size_t extent,w::Identity id,const Stats& s){
    return publish_once(b,extent,id,s)==PublishResult::Published;
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool decode_stats(const uint8_t (&p)[64],w::Identity id,Stats& s){
    if(p[0]!=0xaa||(p[2]!='D'&&p[2]!='F')||!private_codec::retired_header(p,id,p[2]))return false;
    s.coverage=private_codec::get32(p+4);
    if((p[2]=='F')!=bool(s.coverage))return false;
    const uint32_t a=private_codec::get32(p+20),q=private_codec::get32(p+24);
    // Decode bounded two's-complement without implementation-defined casts.
    if((a>260096&&a<0xfffc0000u)||(q>260096&&q<0xfffc0000u))return false;
    s.sum_i=a<=260096?int32_t(a):-int32_t(0u-a);
    s.sum_q=q<=260096?int32_t(q):-int32_t(0u-q);
    s.sum_power=private_codec::get32(p+28);s.peak_power=private_codec::get32(p+32);
    s.rails=private_codec::get32(p+36);s.rate=private_codec::get32(p+40);
    s.capture_ms=private_codec::get32(p+44);s.dsp_ms=private_codec::get32(p+48);
    s.noise_candidate=private_codec::get32(p+52);
    s.noise_bw_hz=private_codec::get32(p+56);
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
