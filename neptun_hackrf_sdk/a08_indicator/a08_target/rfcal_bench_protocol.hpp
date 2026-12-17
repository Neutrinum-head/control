// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <cstddef>
#include "private_codec.hpp"

// Private USB bench transport. No production IPC/SD format changes.
// Explicit little-endian framing; fixed reference context, RX only.
namespace neptun_indicator::rfcal_bench {
namespace codec=private_codec;
constexpr uint32_t request_magic=0x3142434eu; // NCB1
constexpr uint32_t reply_magic=0x3152434eu;   // NCR1
constexpr size_t request_bytes=16, reply_bytes=48;
constexpr int16_t unavailable=INT16_MIN;
constexpr uint64_t reference_hz=100000000ull;
constexpr uint32_t rate_hz=20000000u, width_hz=1000000u;
constexpr uint64_t tuned_hz=97500000ull;
enum Op:uint8_t {Hello=1,Measure=2,End=3,LinkHello=4,GridMeasure=5,GridHello=6,WideOff=7,WideOn=8,WideHello=9,CheckHello=10,WideBatchOff=11,WideBatchOn=12,GainHello=13,GainOff=14,GainOn=15};
enum Status:uint8_t {Ready=1,Raw=2,Ended=3,Invalid=4};
// New opt-in session, legacy packets and replies stay byte-identical.
// Grid first envelope: integer MHz 10..800, AMP off, total nominal gain
// <= the already exercised 32 dB. No claim of calibrated gain.
struct Request {
    uint32_t sequence{};uint8_t op{};
    uint32_t mhz{};uint8_t gain{};
};
// Wide mode keeps the 16-byte frame: 100 kHz frequency code,
// full nominal gain byte, separate AMP operation.
inline bool batch(const Request& r){return r.op==WideBatchOff||r.op==WideBatchOn;}
inline bool gain(const Request& r){return r.op==GainOff||r.op==GainOn;}
inline bool wide(const Request& r){return r.op==WideOff||r.op==WideOn||batch(r)||gain(r);}
inline bool grid(const Request& r){return r.op==GridMeasure||wide(r);}
inline bool amp(const Request& r){return r.op==WideOn||r.op==WideBatchOn||r.op==GainOn;}
inline unsigned lna(const Request& r){return grid(r)?8u*(r.gain>>5):16u;}
inline unsigned vga(const Request& r){return grid(r)?2u*(r.gain&31u):16u;}
inline uint64_t frequency(const Request& r){
    return wide(r)?uint64_t(r.mhz)*100000u:r.op==GridMeasure?uint64_t(r.mhz)*1000000u:reference_hz;
}
inline uint32_t width(const Request& r){return wide(r)&&r.mhz<10?100000u:width_hz;}
inline bool context_valid(const Request& r){
    if(wide(r))return r.mhz&&r.mhz<=70000&&r.gain<192;
    if(r.op==GridMeasure)return r.mhz>=10&&r.mhz<=800&&lna(r)+vga(r)<=32;
    return !r.mhz&&!r.gain;
}
inline bool decode(const uint8_t* b,Request& r){
    if(codec::get32(b)!=request_magic||!codec::get32(b+4)||
       codec::get32(b+12)!=codec::checksum(b,12))return false;
    const uint8_t op=b[8]&0x7fu;
    if(op<Hello||op>GainOn)return false;
    const uint32_t code=unsigned(b[9])|(unsigned(b[10])<<8);
    const bool extended=(b[8]&0x80u)!=0;
    const Request next{codec::get32(b+4),op,code+(extended?60000u:0u),b[11]};
    if(extended?(!wide(next)||!code||code>10000u):(wide(next)&&code>60000u))return false;
    if(!context_valid(next))return false;
    r=next;return true;
}
// One bounded batch owns one RF context, but each block retires independently.
enum class Completion:uint8_t {Invalid,Continue,Final};
class Batch {
    uint8_t remaining_{};
public:
    void reset(){remaining_=0;}
    void begin(const Request& r){remaining_=batch(r)?32:1;}
    Completion retire(bool good,bool tuned){
        if(!remaining_||!good){reset();return Completion::Invalid;}
        if(!--remaining_)return Completion::Final;
        if(!tuned){reset();return Completion::Invalid;}
        return Completion::Continue;
    }
};
class Input {
    uint8_t bytes_[request_bytes]{};
    size_t used_{};
public:
    void reset(){used_=0;}
    bool byte(uint8_t x,Request& out){
        if(used_<4&&x!=uint8_t(request_magic>>(8*used_))){
            used_=x==uint8_t(request_magic)?1u:0u;
            if(used_)bytes_[0]=x;
            return false;
        }
        bytes_[used_++]=x;
        if(used_!=request_bytes)return false;
        used_=0;
        return decode(bytes_,out);
    }
};
class Gate {
    uint32_t last_{};
    uint8_t mode_{};
    bool link_only_{},wide_allowed_{},gain_allowed_{};
public:
    void reset(bool link_only=false,bool wide_allowed=false,bool gain_allowed=false){
        last_=0;mode_=0;link_only_=link_only;
        // Explicit conducted admission is exclusive of terminated/link.
        gain_allowed_=!link_only&&!wide_allowed&&gain_allowed;
        wide_allowed_=!gain_allowed&&wide_allowed;
    }
    bool checking()const{return mode_==CheckHello;}
    bool admit(Request r){
        if(!r.sequence||r.sequence<=last_||!context_valid(r))return false;
        // Wide mode requires independent local confirmation.
        if(!mode_){
            if(link_only_?r.op!=LinkHello:gain_allowed_?r.op!=GainHello:
               (r.op!=Hello&&r.op!=GridHello&&r.op!=CheckHello&&
                !(wide_allowed_&&r.op==WideHello)))return false;
            mode_=r.op;
        }else if(r.op!=End){
            if(mode_==LinkHello)return false;
            if(mode_==GainHello?!gain(r):
               mode_==WideHello?(!wide(r)||gain(r)):
               r.op!=(mode_==GridHello?GridMeasure:Measure))return false;
        }
        last_=r.sequence;if(r.op==End)mode_=0;return true;
    }
};
struct Observation {
    uint64_t epoch{};
    uint32_t transaction{},rate{},sum{},peak{},coverage{};
    uint16_t rails{};
    int16_t db10{unavailable};
};
inline bool valid(const Observation& v){
    return v.epoch&&v.transaction&&v.rate==rate_hz&&
           v.coverage==0x808u&&!v.rails&&v.db10!=unavailable&&
           v.peak<=32768u&&v.sum<=2048u*v.peak;
}
// Same conservative host headroom for every source-free batched block.
inline bool batch_valid(const Observation& v){return valid(v)&&v.db10>=-1200&&v.db10<=-150&&v.peak<8192;}
// Status-only replies carry no Observation. Avoid an aggregate copy at
// each M0 caller and clear the exact wire payload on every non-RAW reply.
inline void encode_reply_from(uint8_t (&b)[reply_bytes],const Request& r,Status status,const Observation* v){
    if(status==Raw&&(!v||!valid(*v)))status=Invalid;
    codec::put32(b,reply_magic);codec::put32(b+4,r.sequence);
    b[8]=status;b[9]=uint8_t(r.op|((wide(r)&&r.mhz>60000u)?0x80u:0u));
    if(status==Raw){
        const auto d=uint16_t(v->db10);b[10]=uint8_t(d);b[11]=uint8_t(d>>8);
        codec::put64(b+12,v->epoch);codec::put32(b+20,v->transaction);
        codec::put32(b+24,v->rate);codec::put32(b+28,v->sum);
        codec::put32(b+32,v->peak);codec::put32(b+36,v->coverage);
        b[40]=uint8_t(v->rails);b[41]=uint8_t(v->rails>>8);
    }else{
        for(unsigned i=10;i<42;++i)b[i]=0;
        b[11]=0x80;
    }
    b[42]=b[43]=0;codec::put32(b+44,codec::checksum(b,44));
}
inline void encode_reply(uint8_t (&b)[reply_bytes],const Request& r,Status status,const Observation& v={}){
    encode_reply_from(b,r,status,&v);
}
}
