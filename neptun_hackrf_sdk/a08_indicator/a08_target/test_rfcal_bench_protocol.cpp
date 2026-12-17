// SPDX-License-Identifier: GPL-2.0-or-later
#include "rfcal_bench_protocol.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
namespace b=neptun_indicator::rfcal_bench;
namespace c=neptun_indicator::private_codec;
static void request(uint8_t (&p)[16],uint32_t seq,uint8_t op){
    std::memset(p,0,sizeof p);c::put32(p,b::request_magic);
    c::put32(p+4,seq);p[8]=op;c::put32(p+12,c::checksum(p,12));
}
// Independent legacy encoder used only as a byte-for-byte HOST oracle.
static void legacy_reply(uint8_t (&p)[48],b::Request r,b::Status status,b::Observation v){
    if(status==b::Raw&&!b::valid(v)){status=b::Invalid;v={};}
    if(status!=b::Raw)v={};
    c::put32(p,b::reply_magic);c::put32(p+4,r.sequence);
    p[8]=status;p[9]=r.op;
    const auto d=uint16_t(v.db10);p[10]=uint8_t(d);p[11]=uint8_t(d>>8);
    c::put64(p+12,v.epoch);c::put32(p+20,v.transaction);
    c::put32(p+24,v.rate);c::put32(p+28,v.sum);
    c::put32(p+32,v.peak);c::put32(p+36,v.coverage);
    p[40]=uint8_t(v.rails);p[41]=uint8_t(v.rails>>8);
    p[42]=p[43]=0;c::put32(p+44,c::checksum(p,44));
}
int main(){
    uint8_t p[16];b::Request r{};request(p,0x12345678,b::Hello);
    const uint8_t golden[]={0x4e,0x43,0x42,0x31,0x78,0x56,0x34,0x12,1,0,0,0,0xf6,0x29,0x16,0xac};
    assert(std::memcmp(p,golden,16)==0);
    assert(b::decode(p,r)&&r.sequence==0x12345678&&r.op==b::Hello);
    for(unsigned i=0;i<128;++i){
        p[i/8]^=uint8_t(1u<<(i%8));assert(!b::decode(p,r));p[i/8]^=uint8_t(1u<<(i%8));
    }
    for(unsigned cut=0;cut<16;++cut){
        b::Input in;assert(!in.byte('x',r));assert(!in.byte('N',r));
        for(unsigned i=0;i<cut;++i)assert(!in.byte(p[i],r));
        for(unsigned i=cut;i<16;++i)assert(in.byte(p[i],r)==(i==15));
        assert(r.sequence==0x12345678);
    }
    b::Input in;
    for(unsigned n=0;n<2;++n)for(unsigned i=0;i<16;++i)assert(in.byte(p[i],r)==(i==15));
    b::Gate g;assert(!g.admit({1,b::Measure}));assert(!g.admit({0,b::Hello}));
    assert(g.admit({10,b::Hello}));assert(!g.admit({11,b::Hello}));
    assert(!g.admit({10,b::Measure}));assert(g.admit({11,b::Measure}));
    assert(!g.admit({11,b::Measure}));assert(g.admit({12,b::End}));
    assert(!g.admit({13,b::Measure}));g.reset();assert(g.admit({1,b::Hello}));
    // Local USB LINK never admits a measurement, even after a valid
    // handshake, nor can ordinary HELLO upgrade it to the RF bench.
    g.reset(true);
    assert(!g.admit({1,b::Hello}));assert(!g.admit({1,b::Measure}));
    assert(g.admit({1,b::LinkHello}));assert(!g.admit({2,b::Hello}));
    assert(!g.admit({2,b::Measure}));assert(!g.admit({2,b::LinkHello}));
    assert(!g.admit({2,255}));assert(g.admit({2,b::End}));
    assert(!g.admit({3,b::Measure}));assert(!g.admit({3,b::Hello}));
    g.reset();assert(!g.admit({1,b::LinkHello}));assert(g.admit({1,b::Hello}));
    request(p,0x12345678,b::LinkHello);
    const uint8_t link_golden[]={0x4e,0x43,0x42,0x31,0x78,0x56,0x34,0x12,4,0,0,0,0xc3,0x6c,0x91,0xbb};
    assert(std::memcmp(p,link_golden,16)==0&&b::decode(p,r)&&r.op==b::LinkHello);
    for(unsigned i=0;i<128;++i){
        p[i/8]^=uint8_t(1u<<(i%8));assert(!b::decode(p,r));p[i/8]^=uint8_t(1u<<(i%8));
    }
    // Every representable gain byte and MHz field tested independently.
    for(unsigned mhz:{0u,9u,10u,100u,800u,801u,65535u}){
        for(unsigned gain=0;gain<256;++gain){
            request(p,100,b::GridMeasure);
            p[9]=uint8_t(mhz);p[10]=uint8_t(mhz>>8);p[11]=uint8_t(gain);
            c::put32(p+12,c::checksum(p,12));
            const bool expected=mhz>=10&&mhz<=800&&8*(gain>>5)+2*(gain&31)<=32;
            assert(b::decode(p,r)==expected);
            if(expected)assert(b::frequency(r)==mhz*1000000u&&b::lna(r)==8*(gain>>5)&&b::vga(r)==2*(gain&31));
        }
    }
    g.reset(true);assert(!g.admit({1,b::GridHello}));assert(g.admit({1,b::LinkHello}));
    assert(!g.admit({2,b::GridMeasure,100,72}));assert(g.admit({2,b::End}));
    g.reset();assert(g.admit({1,b::Hello}));assert(!g.admit({2,b::GridMeasure,100,72}));
    assert(g.admit({2,b::End}));g.reset();assert(g.admit({1,b::GridHello}));
    assert(!g.admit({2,b::Measure}));assert(!g.admit({2,b::GridMeasure,801,72}));
    assert(g.admit({2,b::GridMeasure,100,72}));assert(!g.admit({2,b::GridMeasure,200,72}));
    assert(g.admit({3,b::GridMeasure,800,128}));assert(g.admit({4,b::End}));
    assert(!g.admit({5,b::GridMeasure,100,72}));
    for(unsigned code:{0u,1u,9u,10u,1000u,60000u,60001u,65535u})
        for(unsigned gain=0;gain<256;++gain)
            for(unsigned op:{unsigned(b::WideOff),unsigned(b::WideOn),unsigned(b::WideBatchOff),unsigned(b::WideBatchOn)}){
                request(p,100,uint8_t(op));
                p[9]=uint8_t(code);p[10]=uint8_t(code>>8);p[11]=uint8_t(gain);
                c::put32(p+12,c::checksum(p,12));
                const bool expected=code>=1&&code<=60000&&gain<192;
                assert(b::decode(p,r)==expected);
                if(expected){
                    assert(b::frequency(r)==uint64_t(code)*100000u);
                    assert(b::width(r)==(code<10?100000u:1000000u));
                    assert(b::lna(r)==8*(gain>>5)&&b::vga(r)==2*(gain&31));
                    assert(b::amp(r)==(op==b::WideOn||op==b::WideBatchOn));
                    assert(b::batch(r)==(op==b::WideBatchOff||op==b::WideBatchOn));
                }
            }
    g.reset();assert(!g.admit({1,b::WideHello}));
    g.reset(true,true);assert(!g.admit({1,b::WideHello}));
    g.reset(false,true);assert(g.admit({1,b::WideHello}));
    assert(!g.admit({2,b::GridMeasure,100,72}));
    assert(g.admit({2,b::WideOff,1,191}));
    assert(g.admit({3,b::WideOn,60000,191}));
    assert(g.admit({4,b::WideBatchOff,1000,72}));
    assert(g.admit({5,b::WideBatchOn,1000,72}));
    assert(g.admit({6,b::End}));
    g.reset();assert(g.admit({1,b::GridHello}));
    assert(!g.admit({2,b::WideBatchOff,1000,72}));
    g.reset(true,true);assert(g.admit({1,b::LinkHello}));
    assert(!g.admit({2,b::WideBatchOn,1000,72}));
    // Conducted gain is a separate local authorization. It cannot be
    // selected by an ordinary, link-only or terminated-noise session.
    for(unsigned flags=0;flags<8;++flags){
        b::Gate admission;admission.reset(flags&1,flags&2,flags&4);
        const bool allowed=flags==4;
        assert(admission.admit({1,b::GainHello})==allowed);
        if(allowed){
            assert(!admission.admit({2,b::WideOff,1,191}));
            assert(!admission.admit({2,b::WideBatchOn,60000,191}));
            assert(!admission.admit({2,b::GridMeasure,100,72}));
            assert(admission.admit({2,b::GainOff,1,191}));
            assert(!admission.admit({2,b::GainOn,60000,191}));
            assert(admission.admit({3,b::GainOn,60000,191}));
            assert(admission.admit({4,b::End}));
            assert(!admission.admit({5,b::GainOn,1,0}));
        }
    }
    g.reset(false,true);assert(g.admit({1,b::WideHello}));
    assert(!g.admit({2,b::GainOn,60000,191}));
    assert(g.admit({2,b::WideOn,60000,191}));
    for(unsigned code:{0u,1u,9u,10u,60000u,60001u,65535u})
        for(unsigned gain=0;gain<256;++gain)
            for(unsigned op:{unsigned(b::GainOff),unsigned(b::GainOn)}){
                request(p,100,uint8_t(op));p[9]=uint8_t(code);p[10]=uint8_t(code>>8);p[11]=uint8_t(gain);
                c::put32(p+12,c::checksum(p,12));
                const bool expected=code>=1&&code<=60000&&gain<192;
                assert(b::decode(p,r)==expected);
                if(expected){
                    assert(b::gain(r)&&b::wide(r)&&!b::batch(r));
                    assert(b::amp(r)==(op==b::GainOn));
                    assert(b::frequency(r)==uint64_t(code)*100000u);
                }
            }
    for(unsigned code:{0u,1u,5000u,10000u,10001u,65535u})
        for(unsigned op:{unsigned(b::WideOff),unsigned(b::WideOn),unsigned(b::WideBatchOff),unsigned(b::WideBatchOn),unsigned(b::GainOff),unsigned(b::GainOn),unsigned(b::Hello)}){
            request(p,100,uint8_t(op|128u));p[9]=uint8_t(code);p[10]=uint8_t(code>>8);p[11]=191;
            c::put32(p+12,c::checksum(p,12));
            const bool expected=code&&code<=10000&&op!=b::Hello;
            assert(b::decode(p,r)==expected);
            if(expected){
                assert(r.op==op&&b::frequency(r)==uint64_t(60000+code)*100000u);
                b::Gate high;high.reset(false,false,true);assert(high.admit({1,b::GainHello}));
                assert(high.admit(r)==b::gain(r));
                high.reset(false,true);assert(high.admit({1,b::WideHello}));
                assert(high.admit(r)==!b::gain(r));
                uint8_t reply[48];b::encode_reply(reply,r,b::Ready);
                assert(reply[9]==(op|128u));
            }
        }
    std::puts("RFCAL_7GHZ_WIRE_HOST_PASS");
    std::puts("RFCAL_GAIN_ADMISSION_HOST_PASS exclusive local modes and wide single RX");
    b::Batch batch;
    assert(batch.retire(true,true)==b::Completion::Invalid);
    batch.begin({1,b::WideOff,1000,72});
    assert(batch.retire(true,false)==b::Completion::Final);
    batch.begin({1,b::WideBatchOff,1000,72});
    for(unsigned i=0;i<31;++i)assert(batch.retire(true,true)==b::Completion::Continue);
    assert(batch.retire(true,false)==b::Completion::Final);
    assert(batch.retire(true,true)==b::Completion::Invalid);
    for(unsigned i=0;i<32;++i){
        batch.begin({1,b::WideBatchOn,1000,72});
        for(unsigned j=0;j<i;++j)assert(batch.retire(true,true)==b::Completion::Continue);
        assert(batch.retire(false,true)==b::Completion::Invalid);
        assert(batch.retire(true,true)==b::Completion::Invalid);
    }
    batch.begin({1,b::WideBatchOff,1000,72});
    assert(batch.retire(true,false)==b::Completion::Invalid);
    batch.begin({1,b::WideBatchOff,1000,72});batch.reset();
    assert(batch.retire(true,true)==b::Completion::Invalid);
    uint8_t q[48];b::Observation v{7,3,b::rate_hz,2048,10,0x808,0,-500};
    assert(b::valid(v)&&b::batch_valid(v));
    v.db10=-1201;assert(!b::batch_valid(v));v.db10=-1200;assert(b::batch_valid(v));
    v.db10=-149;assert(!b::batch_valid(v));v.db10=-150;assert(b::batch_valid(v));
    v.peak=8192;assert(!b::batch_valid(v));v.peak=8191;assert(b::batch_valid(v));
    v.db10=-500;v.peak=10;
    b::encode_reply(q,{11,b::Measure},b::Raw,v);
    assert(c::get32(q)==b::reply_magic&&c::get32(q+4)==11&&q[8]==b::Raw&&q[9]==b::Measure);
    assert(q[10]==0x0c&&q[11]==0xfe&&c::get64(q+12)==7&&c::get32(q+20)==3);
    assert(c::get32(q+44)==c::checksum(q,44));
    v.rails=1;b::encode_reply(q,{12,b::Measure},b::Raw,v);assert(q[8]==b::Invalid);
    assert(q[10]==0&&q[11]==0x80&&c::get64(q+12)==0&&c::get32(q+36)==0);
    v.rails=0;v.coverage=0x708;assert(!b::valid(v));v.coverage=0x808;
    v.epoch=0;assert(!b::valid(v));v.epoch=7;v.db10=b::unavailable;assert(!b::valid(v));
    v.db10=-500;v.peak=1;v.sum=2049;assert(!b::valid(v));
    b::encode_reply(q,{1,b::LinkHello},b::Ready,v);
    assert(q[8]==b::Ready&&q[9]==b::LinkHello&&q[10]==0&&q[11]==0x80&&c::get64(q+12)==0);
    assert(c::get32(q+44)==c::checksum(q,44));
    // All status/op combinations, valid/invalid/absent observations,
    // poison-filled output proves the new encoder overwrites every byte.
    const b::Observation observations[]={{},{7,3,b::rate_hz,2048,10,0x808,0,-500},
        {0x1234567887654321ull,0xabcdef01u,b::rate_hz,32768,32768,0x808,0,-150},
        {7,3,b::rate_hz,2048,10,0x808,1,-500}};
    for(unsigned op=1;op<=12;++op)for(unsigned status=1;status<=4;++status){
        const b::Request req{0xabcdef01u,uint8_t(op),1000,72};
        const auto st=b::Status(status);
        for(const auto& obs:observations){
            uint8_t expected[48];legacy_reply(expected,req,st,obs);
            std::memset(q,0xa5,sizeof q);
            b::encode_reply_from(q,req,st,&obs);
            assert(std::memcmp(q,expected,sizeof q)==0);
        }
        uint8_t expected[48];legacy_reply(expected,req,st,{});
        std::memset(q,0xa5,sizeof q);
        b::encode_reply_from(q,req,st,nullptr);
        assert(std::memcmp(q,expected,sizeof q)==0);
    }
    std::puts("RFCAL BENCH HOST PASS 256 bit corruptions, framing, replay, validity, local link isolation");
}
