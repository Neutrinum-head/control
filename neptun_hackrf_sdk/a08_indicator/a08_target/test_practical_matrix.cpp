// SPDX-License-Identifier: GPL-2.0-or-later
#include "practical_matrix.hpp"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <initializer_list>
namespace p=neptun_indicator::practical_cal;
namespace c=neptun_indicator::private_codec;
struct Memory{uint8_t bytes[48]{};unsigned cursor{},closes{};bool fail_close{};};
static bool close(void* v){auto& m=*static_cast<Memory*>(v);++m.closes;return !m.fail_close;}
static bool read(void* v,uint8_t* b,size_t n){
    auto& m=*static_cast<Memory*>(v);
    if(n>sizeof m.bytes-m.cursor)return false;
    std::memcpy(b,m.bytes+m.cursor,n);m.cursor+=n;return true;
}
static void row(uint8_t* b,unsigned f,unsigned g,unsigned a,int16_t k,int16_t n){
    b[0]=uint8_t(f);b[1]=uint8_t(f>>8);b[2]=uint8_t(g);b[3]=uint8_t(a);
    b[4]=uint8_t(k);b[5]=uint8_t(uint16_t(k)>>8);
    b[6]=uint8_t(n);b[7]=uint8_t(uint16_t(n)>>8);
}
static void seal(Memory& m){
    c::put32(m.bytes,p::magic);c::put32(m.bytes+4,3);
    c::put32(m.bytes+8,c::checksum(m.bytes+24,24));
    c::put32(m.bytes+12,p::rate);c::put32(m.bytes+16,p::sdk_tag);
    c::put32(m.bytes+20,c::checksum(m.bytes,20));m.cursor=0;
}
int main(int argc,char** argv){
    Memory m;row(m.bytes+24,1000,72,0,-128,-589);
    row(m.bytes+32,2000,72,0,-148,-609);
    row(m.bytes+40,3000,72,0,p::unavailable,-629);seal(m);
    p::Bracket empty{};
    for(const p::Key key: {p::Key{1,0,0},p::Key{60000,191,1}}){
        const auto missing=empty.result(key);
        assert(!missing.found&&!missing.interpolated&&missing.value.correction==p::unavailable&&missing.value.terminated_floor==p::unavailable);
    }
    p::Match a;assert(p::lookup(sizeof m.bytes,&m,read,{1000,72,0},a)&&a.found&&!a.interpolated);
    assert(p::nominal_dbm(a.value,-472)==-600);
    m.cursor=0;assert(p::lookup(sizeof m.bytes,&m,read,{1500,72,0},a)&&a.interpolated);
    assert(a.value.correction==-138&&a.value.terminated_floor==-599);
    m.cursor=0;assert(p::lookup(sizeof m.bytes,&m,read,{2500,72,0},a)&&a.interpolated);
    assert(a.value.correction==p::unavailable&&a.value.terminated_floor==-619);
    m.cursor=0;assert(p::lookup(sizeof m.bytes,&m,read,{900,72,0},a)&&!a.found);
    m.cursor=0;assert(p::lookup(sizeof m.bytes,&m,read,{1000,72,1},a)&&!a.found);
    m.bytes[44]^=1;m.cursor=0;assert(!p::lookup(sizeof m.bytes,&m,read,{1000,72,0},a)&&!a.found);
    m.bytes[44]^=1;row(m.bytes+40,2000,72,0,-148,-609);seal(m);
    assert(!p::lookup(sizeof m.bytes,&m,read,{1000,72,0},a));
    // Cache and scalar reader must agree exactly, including missing
    // fields, different gain/AMP, no extrapolation, and rejected file.
    row(m.bytes+40,3000,72,0,p::unavailable,-629);seal(m);
    const p::Key keys[]={{1000,72,0},{1500,72,0},{2500,72,0},{3000,72,0},
        {900,72,0},{1000,72,1},{1000,71,0},{3100,72,0}};
    p::Client<8> client;
    assert(client.prepare(sizeof m.bytes,&m,read,keys,8)&&m.cursor==sizeof m.bytes);
    for(auto key:keys){
        p::Match cached{},single{};
        assert(client.get(key,cached));
        m.cursor=0;assert(p::lookup(sizeof m.bytes,&m,read,key,single));
        assert(cached.found==single.found&&cached.interpolated==single.interpolated);
        assert(cached.value.correction==single.value.correction&&cached.value.terminated_floor==single.value.terminated_floor);
    }
    m.cursor=0;assert(!client.get({2000,72,0},a)&&m.cursor==0&&!a.found);
    // Lookup from cache is independent of subsequent file mutations.
    m.bytes[44]^=1;
    assert(client.get(keys[0],a)&&a.found&&a.value.correction==-128&&m.cursor==0);
    assert(!client.prepare(sizeof m.bytes,&m,read,keys,8)&&!client.get(keys[0],a)&&!a.found);
    m.bytes[44]^=1;m.cursor=0;
    assert(client.prepare(sizeof m.bytes,&m,read,keys,8));client.reset();
    assert(!client.get(keys[0],a));
    m.cursor=0;assert(!client.prepare(sizeof m.bytes,&m,read,keys,9)&&m.cursor==0);
    const p::Key invalid[]={{0,72,0}};
    assert(!client.prepare(sizeof m.bytes,&m,read,invalid,1)&&m.cursor==0);
    // Route and width boundaries reject interpolation, even when both
    // endpoints exist. Exact endpoints still preserve their values.
    for(unsigned edge=10;edge<=25800;edge=edge==10?23200:edge==23200?25800:25801){
        row(m.bytes+24,edge-2,72,0,-128,-589);
        row(m.bytes+32,edge+2,72,0,-148,-609);
        row(m.bytes+40,edge+3,72,0,-150,-610);seal(m);
        assert(p::lookup(sizeof m.bytes,&m,read,{uint16_t(edge),72,0},a)&&!a.found);
        m.cursor=0;assert(p::lookup(sizeof m.bytes,&m,read,{uint16_t(edge-2),72,0},a)&&a.found&&!a.interpolated);
    }
    // Lexicographic key remains strictly ordered throughout gain and AMP.
    for(unsigned f: {1u,10u,9000u,9001u,60000u}){
        uint32_t prior=p::order({uint16_t(f),0,0});
        for(unsigned a=0;a<2;++a)for(unsigned g=0;g<192;++g){
            const auto rank=p::order({uint16_t(f),uint8_t(g),uint8_t(a)});
            if(a||g)assert(rank>prior);
            prior=rank;
        }
        if(f<60000)assert(prior<p::order({uint16_t(f+1),0,0}));
    }
    // 900 MHz source waveform transition affects K only, not terminated N.
    row(m.bytes+24,8000,72,0,-128,-589);
    row(m.bytes+32,12000,72,0,-148,-609);
    row(m.bytes+40,13000,72,0,-150,-610);seal(m);
    assert(p::lookup(sizeof m.bytes,&m,read,{9000,72,0},a)&&a.interpolated);
    assert(a.value.correction==p::unavailable&&a.value.terminated_floor==-594);
    m.cursor=0;assert(p::lookup(sizeof m.bytes,&m,read,{8000,72,0},a)&&a.found&&!a.interpolated);
    assert(a.value.correction==-128);
    // Verify the consumer-side binding and close contract independently
    // of the existing scalar and legacy cache regression above.
    row(m.bytes+24,1000,72,0,-128,-589);
    row(m.bytes+32,2000,72,0,-148,-609);
    row(m.bytes+40,3000,72,0,p::unavailable,-629);seal(m);
    const p::Binding binding{42,7,c::get32(m.bytes+8)};
    p::Context ctx{150000000ull,20000000,1000000,12000000,16,16,0,2,
                   p::Context::Metric::SelectedBandIntegrated};
    p::VerifiedClient<2> verified;
    assert(verified.prepare(sizeof m.bytes,&m,read,close,binding,&ctx,1));
    assert(m.closes==1&&m.cursor==sizeof m.bytes);
    assert(verified.get(binding,ctx,a)&&a.found&&a.value.correction==-138);
    for(unsigned i=0;i<4096;++i)assert(verified.get(binding,ctx,a));
    assert(m.closes==1&&m.cursor==sizeof m.bytes);
    auto changed=binding;++changed.revision;assert(!verified.get(changed,ctx,a)&&!a.found);
    changed=binding;++changed.device_token;assert(!verified.get(changed,ctx,a)&&!a.found);
    changed=binding;++changed.payload_digest;assert(!verified.get(changed,ctx,a)&&!a.found);
    auto bad=ctx;
    ++bad.frequency_hz;assert(!verified.get(binding,bad,a)&&!a.found);
    bad=ctx;bad.width_hz=100000;assert(!verified.get(binding,bad,a)&&!a.found);
    bad=ctx;bad.sample_rate=10000000;assert(!verified.get(binding,bad,a)&&!a.found);
    bad=ctx;bad.rf_bandwidth=10000000;assert(!verified.get(binding,bad,a)&&!a.found);
    bad=ctx;bad.dc=1;assert(!verified.get(binding,bad,a)&&!a.found);
    bad=ctx;bad.metric=p::Context::Metric::Unknown;assert(!verified.get(binding,bad,a)&&!a.found);
    bad=ctx;bad.lna=15;assert(!verified.get(binding,bad,a)&&!a.found);
    bad=ctx;bad.vga=17;assert(!verified.get(binding,bad,a)&&!a.found);
    bad=ctx;bad.amp=2;assert(!verified.get(binding,bad,a)&&!a.found);
    m.cursor=0;m.fail_close=true;
    assert(!verified.prepare(sizeof m.bytes,&m,read,close,binding,&ctx,1));
    assert(m.closes==2&&!verified.get(binding,ctx,a)&&!a.found);
    m.fail_close=false;m.cursor=0;
    assert(!verified.prepare(sizeof m.bytes,&m,read,close,changed,&ctx,1));
    assert(m.closes==3&&!verified.get(binding,ctx,a)&&!a.found);
    m.cursor=0;
    assert(!verified.prepare(sizeof m.bytes,&m,read,close,binding,&bad,1));
    assert(m.closes==4&&m.cursor==0&&!verified.get(binding,ctx,a));
    m.cursor=0;
    assert(verified.prepare(sizeof m.bytes,&m,read,close,binding,&ctx,1));
    verified.reset();assert(!verified.get(binding,ctx,a)&&!a.found);
    std::puts("RFCAL_VERIFIED_CLIENT_HOST_PASS binding geometry close and cache");
    if(argc==2){
        auto* f=std::fopen(argv[1],"rb");assert(f);
        Memory cross{};assert(std::fread(cross.bytes,1,sizeof cross.bytes,f)==sizeof cross.bytes);
        assert(std::fgetc(f)==EOF&&std::fclose(f)==0);
        assert(p::lookup(sizeof cross.bytes,&cross,read,{1500,72,0},a)&&a.interpolated);
        assert(a.value.correction==-138&&a.value.terminated_floor==-599);
    }
    // New NPM2 rows preserve the 8-byte wire cell and legacy parser behavior.
    row(m.bytes+24,60000,72,0,-128,-589);
    row(m.bytes+32,65000,72,0,-148,-609);
    row(m.bytes+40,70000,72,0,-168,-629);
    m.bytes[43]|=2;seal(m);c::put32(m.bytes,p::extended_magic);
    c::put32(m.bytes+20,c::checksum(m.bytes,20));
    assert(p::lookup(sizeof m.bytes,&m,read,{70000,72,0},a)&&a.found&&a.value.correction==-168);
    m.cursor=0;assert(p::lookup(sizeof m.bytes,&m,read,{67500,72,0},a)&&a.interpolated&&a.value.correction==-158);
    m.cursor=0;assert(p::lookup(sizeof m.bytes,&m,read,{62500,72,0},a)&&!a.found);
    m.cursor=0;assert(!p::lookup(sizeof m.bytes,&m,read,{70001,72,0},a));
    auto high=ctx;high.frequency_hz=7000000000ull;
    p::Key high_key{};assert(p::context_key(high,high_key)&&high_key.frequency==70000);
    const p::Binding high_binding{42,8,c::get32(m.bytes+8)};
    assert(verified.prepare(sizeof m.bytes,&m,read,close,high_binding,&high,1));
    assert(verified.get(high_binding,high,a)&&a.value.correction==-168);
    seal(m);assert(!p::lookup(sizeof m.bytes,&m,read,{70000,72,0},a)&&!a.found);
    std::puts("RFCAL_NPM2_HOST_PASS 7GHz matrix, cache and legacy rejection");
    std::puts("RFCAL_NPM1_HOST_PASS exact/interpolated/unavailable, CRC/order rejection");
}
