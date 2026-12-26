// SPDX-License-Identifier: GPL-2.0-or-later
#include "profile_storage.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <vector>
namespace ps=neptun_indicator::profile_storage;
namespace p=neptun_indicator::profiles;
struct Stream{
    std::vector<uint8_t> data;
    size_t pos{};
    unsigned calls{},fail_at{UINT32_MAX};
    static bool write(void* ctx,const uint8_t* b,size_t n){
        auto& s=*static_cast<Stream*>(ctx);
        if(s.calls++==s.fail_at)return false;
        s.data.insert(s.data.end(),b,b+n);return true;
    }
    static bool read(void* ctx,uint8_t* b,size_t n){
        auto& s=*static_cast<Stream*>(ctx);
        if(s.calls++==s.fail_at||n>s.data.size()-s.pos)return false;
        std::memcpy(b,s.data.data()+s.pos,n);s.pos+=n;return true;
    }
    void rewind(unsigned fail=UINT32_MAX){pos=0;calls=0;fail_at=fail;}
};
static p::Profile make(p::Entry (&entries)[6]){
    p::Profile a{};
    a.entries=entries;a.capacity=a.count=6;
    a.generation=0x100000007ULL;a.revision=0x1234567800000009ULL;
    assert(a.name.assign("LAB PROFILE"));
    for(unsigned i=0;i<6;++i){
        auto& e=entries[i];
        char name[]="CH 1";name[3]=char('1'+i);assert(e.name.assign(name));
        e.settings.profile_generation=a.generation;e.settings.id=i+1;
        e.settings.range={int64_t(100000000+i*100000),int64_t(100050000+i*100000)};
        e.settings.max_age_us=1000000;e.settings.avg_scale.low=-60.0-i;e.settings.act_scale.low=-50.0-i;
        e.enabled=i&1u;e.amp=(i>>1)&1u;e.lna=uint8_t(8*i);e.vga=uint8_t(2*(30-i));
        e.settle_ms=uint16_t(5+5*i);e.rf.rate=uint8_t(i%3);e.rf.dc=uint8_t((i/2)%3);e.rf.average=uint8_t(i%4);
    }
    assert(p::valid(a,ps::lo,ps::hi));return a;
}
static uint32_t checksum(const uint8_t* b,size_t n){
    uint32_t a=2166136261u;for(size_t i=0;i<n;++i)a=(a^b[i])*16777619u;return a;
}
static uint64_t get(const uint8_t* b,unsigned n){
    uint64_t a=0;for(unsigned i=0;i<n;++i)a|=uint64_t(b[i])<<(8*i);return a;
}
static bool decode(Stream& s,p::Profile& out,uint32_t& digest,unsigned fail=UINT32_MAX){
    s.rewind(fail);return ps::decode(out,s.data.size(),&s,Stream::read,digest);
}
int main(){
    p::Entry entries[6],scratch_entries[6];auto a=make(entries);
    Stream wire;uint32_t digest=0,again=0;
    assert(ps::encode(a,&wire,Stream::write,digest));
    assert(wire.data.size()==ps::header_bytes+6*ps::entry_bytes&&wire.calls==7);
    const auto* h=wire.data.data();
    assert(h[0]=='N'&&h[1]=='I'&&h[2]=='P'&&h[3]==1);
    assert(get(h+4,4)==6&&get(h+8,8)==a.generation&&get(h+16,8)==a.revision);
    assert(std::memcmp(h+24,a.name.bytes,32)==0&&h[56]==a.name.length);
    assert(!h[57]&&!h[58]&&!h[59]&&get(h+60,4)==checksum(h,60));
#ifdef NEPTUN_REPEAT_CANDIDATE
    uint8_t padded[ps::entry_bytes];std::memset(padded,0xA5,sizeof padded);
    assert(ps::header(padded,a)&&std::memcmp(padded,h,ps::header_bytes)==0);
    for(size_t i=ps::header_bytes;i<sizeof padded;++i)assert(padded[i]==0xA5);
    p::Profile hp{};hp.entries=scratch_entries;hp.capacity=6;
    assert(ps::read_header(padded,hp)&&hp.generation==a.generation&&hp.revision==a.revision&&hp.count==6);
#endif
    p::Profile out{};out.entries=scratch_entries;out.capacity=6;
    assert(decode(wire,out,again)&&again==digest&&wire.pos==wire.data.size());
    Stream round;assert(ps::encode(out,&round,Stream::write,again)&&again==digest&&round.data==wire.data);
    unsigned faults=0;
    for(size_t i=0;i<wire.data.size();++i){
        wire.data[i]^=1;assert(!decode(wire,out,again));wire.data[i]^=1;++faults;
    }
    for(unsigned i=0;i<7;++i){
        assert(!decode(wire,out,again,i));++faults;
        Stream broken;broken.fail_at=i;assert(!ps::encode(a,&broken,Stream::write,again));++faults;
    }
    for(size_t n:{size_t(0),size_t(63),size_t(64),size_t(363),size_t(364),wire.data.size()-1,wire.data.size()+1}){
        wire.rewind();assert(!ps::decode(out,n,&wire,Stream::read,again));++faults;
    }
    // Exactly the valid bank-copy domain (disjoint arrays, and same/zero).
    p::Entry dst[8];assert(dst[0].name.assign("BEFORE")&&dst[7].name.assign("AFTER"));
    p::copy_entries(dst+1,a.entries,a.count);p::copy_entries(dst+1,dst+1,6);
    p::copy_entries(nullptr,nullptr,0);
    auto copied=a;copied.entries=dst+1;
    Stream copy;assert(ps::encode(copied,&copy,Stream::write,again)&&again==digest&&copy.data==wire.data);
    assert(dst[0].name.text()=="BEFORE"&&dst[7].name.text()=="AFTER");
    Stream unchanged;assert(ps::encode(a,&unchanged,Stream::write,again)&&again==digest&&unchanged.data==wire.data);
    std::printf("ASTRA_REPEAT_STORAGE_EXACT_PASS wire=%zu digest=%08x failures=%u\n",wire.data.size(),unsigned(digest),faults);
}
