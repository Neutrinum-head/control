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
enum Op:uint8_t {Hello=1,Measure=2,End=3,LinkHello=4,GridMeasure=5,GridHello=6};
enum Status:uint8_t {Ready=1,Raw=2,Ended=3,Invalid=4};
// New opt-in session, legacy packets and replies stay byte-identical.
// Grid first envelope: integer MHz 10..800, AMP off, total nominal gain
// <= the already exercised 32 dB. No claim of calibrated gain.
struct Request {
    uint32_t sequence{};uint8_t op{};
    uint16_t mhz{};uint8_t gain{};
};
inline unsigned lna(const Request& r){return r.op==GridMeasure?8u*(r.gain>>5):16u;}
inline unsigned vga(const Request& r){return r.op==GridMeasure?2u*(r.gain&31u):16u;}
inline uint32_t frequency(const Request& r){return r.op==GridMeasure?uint32_t(r.mhz)*1000000u:uint32_t(reference_hz);}
inline bool grid_valid(const Request& r){
    return r.mhz>=10&&r.mhz<=800&&lna(r)<=32&&lna(r)+vga(r)<=32;
}
inline bool decode(const uint8_t* b,Request& r){
    if(codec::get32(b)!=request_magic||!codec::get32(b+4)||
       b[8]<Hello||b[8]>GridHello||
       codec::get32(b+12)!=codec::checksum(b,12))return false;
    const Request next{codec::get32(b+4),b[8],uint16_t(unsigned(b[9])|(unsigned(b[10])<<8)),b[11]};
    if(next.op==GridMeasure?!grid_valid(next):(next.mhz||next.gain))return false;
    r=next;return true;
}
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
    bool hello_{},link_only_{},grid_{};
public:
    void reset(bool link_only=false){last_=0;hello_=false;link_only_=link_only;grid_=false;}
    bool admit(Request r){
        if(!r.sequence||r.sequence<=last_)return false;
        if(r.op==GridMeasure?!grid_valid(r):(r.mhz||r.gain))return false;
        // Local mode selection is authoritative; host cannot elevate it.
        if(!hello_){
            if(link_only_?r.op!=LinkHello:(r.op!=Hello&&r.op!=GridHello))return false;
            grid_=r.op==GridHello;
        }else if(r.op!=End&&(link_only_||r.op!=(grid_?GridMeasure:Measure)))return false;
        last_=r.sequence;hello_=r.op!=End;return true;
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
inline void encode_reply(uint8_t (&b)[reply_bytes],Request r,Status status,Observation v={}){
    if(status==Raw&&!valid(v)){status=Invalid;v={};}
    if(status!=Raw)v={};
    codec::put32(b,reply_magic);codec::put32(b+4,r.sequence);
    b[8]=status;b[9]=r.op;
    const auto d=uint16_t(v.db10);b[10]=uint8_t(d);b[11]=uint8_t(d>>8);
    codec::put64(b+12,v.epoch);codec::put32(b+20,v.transaction);
    codec::put32(b+24,v.rate);codec::put32(b+28,v.sum);
    codec::put32(b+32,v.peak);codec::put32(b+36,v.coverage);
    b[40]=uint8_t(v.rails);b[41]=uint8_t(v.rails>>8);
    b[42]=b[43]=0;codec::put32(b+44,codec::checksum(b,44));
}
}
